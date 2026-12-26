#include "Papyrus/PythonCall.h"

#include <cmath>

#include "Core/Diagnostics.h"
#include "Engine/EventBridge.h"
#include "Engine/GameThreadDispatcher.h"
#include "Runtime/PythonRuntime.h"

namespace SPF::Papyrus
{
	namespace
	{
		using Kind = PythonCall::Kind;

		struct Pending
		{
			RE::VMStackID                         stackId{ 0 };
			Kind                                  kind{ Kind::kJson };
			std::chrono::steady_clock::time_point started;
			std::string                           function;
			bool                                  answered{ false };  // result ready, delivery pending
			bool                                  ok{ false };
			nlohmann::json                        result;
		};

		constexpr std::size_t kMaxPending = 1024;

		std::mutex                               g_mutex;
		std::unordered_map<std::string, Pending> g_pending;
		std::atomic<std::uint64_t>               g_seq{ 0 };

		std::int32_t ToInt(const nlohmann::json& a_v)
		{
			double d = 0.0;
			if (a_v.is_number()) d = a_v.get<double>();
			else if (a_v.is_boolean()) d = a_v.get<bool>() ? 1.0 : 0.0;
			if (!std::isfinite(d)) return 0;
			d = std::clamp(d, -2147483648.0, 2147483647.0);
			return static_cast<std::int32_t>(d);
		}

		RE::FormID ToFormId(const nlohmann::json& a_v)
		{
			const nlohmann::json* v = &a_v;
			if (a_v.is_object()) {
				const auto it = a_v.find("form_id");
				if (it == a_v.end()) return 0;
				v = &*it;
			}
			if (v->is_number_unsigned()) {
				const auto u = v->get<std::uint64_t>();
				return u <= 0xFFFFFFFFull ? static_cast<RE::FormID>(u) : 0;
			}
			if (v->is_number_integer()) {
				const auto i = v->get<std::int64_t>();
				return (i > 0 && i <= 0xFFFFFFFFll) ? static_cast<RE::FormID>(i) : 0;
			}
			if (v->is_number_float()) {
				const double d = v->get<double>();
				return (std::isfinite(d) && d > 0.0 && d <= 4294967295.0 && d == std::floor(d)) ? static_cast<RE::FormID>(d) : 0;
			}
			return 0;
		}

		template <class T>
		void ReturnDefault(RE::BSScript::Internal::VirtualMachine* a_vm, RE::VMStackID a_stack)
		{
			a_vm->ReturnLatentResult<T>(a_stack, T{});
		}

		void ReturnValueImpl(RE::BSScript::Internal::VirtualMachine* vm, RE::VMStackID a_stack, Kind a_kind, bool a_ok, const nlohmann::json& a_val)
		{
			static const nlohmann::json kNull;
			const nlohmann::json&       v = a_ok ? a_val : kNull;
			switch (a_kind) {
			case Kind::kInt:
				vm->ReturnLatentResult<std::int32_t>(a_stack, ToInt(v));
				break;
			case Kind::kFloat:
				{
					const double d = v.is_number() ? v.get<double>() : 0.0;
					vm->ReturnLatentResult<float>(a_stack, std::isfinite(d) ? static_cast<float>(d) : 0.0f);
					break;
				}
			case Kind::kBool:
				vm->ReturnLatentResult<bool>(a_stack, v.is_boolean() ? v.get<bool>() : (v.is_number() ? v.get<double>() != 0.0 : (v.is_string() ? !v.get_ref<const std::string&>().empty() : false)));
				break;
			case Kind::kString:
				vm->ReturnLatentResult<RE::BSFixedString>(a_stack, RE::BSFixedString(v.is_string() ? v.get<std::string>() : (v.is_null() ? std::string{} : v.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace))));
				break;
			case Kind::kForm:
				{
					const RE::FormID fid = ToFormId(v);
					vm->ReturnLatentResult<RE::TESForm*>(a_stack, fid ? RE::TESForm::LookupByID(fid) : nullptr);
					break;
				}
			default:
				vm->ReturnLatentResult<RE::BSFixedString>(a_stack, RE::BSFixedString(a_ok ? v.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) : std::string{}));
				break;
			}
		}

		// Must always answer the stack: a latent call that never gets a result hangs forever.
		void ReturnValue(RE::VMStackID a_stack, Kind a_kind, bool a_ok, const nlohmann::json& a_val)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm) return;
			try {
				ReturnValueImpl(vm, a_stack, a_kind, a_ok, a_val);
				return;
			} catch (...) {
			}
			try {
				ReturnValueImpl(vm, a_stack, a_kind, false, nullptr);
			} catch (...) {
			}
		}

		RE::BSScript::LatentStatus Start(RE::VMStackID a_stack, Kind a_kind, std::string a_fn, std::string a_argsJson)
		{
			if (a_fn.empty() || !Runtime::PythonRuntime::GetSingleton()->IsReady()) {
				return RE::BSScript::LatentStatus::kFailed;  // returns None/0 immediately
			}
			nlohmann::json args = nlohmann::json::array();
			if (!a_argsJson.empty()) {
				try {
					args = nlohmann::json::parse(a_argsJson);
					// An object holds arguments by name.
					if (!args.is_array() && !args.is_object()) args = nlohmann::json::array({ args });
				} catch (...) {
					args = nlohmann::json::array({ a_argsJson });  // raw string argument
				}
			}
			const auto callId = std::format("pc:{}", g_seq.fetch_add(1) + 1);
			{
				std::scoped_lock lk(g_mutex);
				if (g_pending.size() >= kMaxPending) {
					Core::Diagnostics::GetSingleton()->Record("warn", "PythonCall",
						std::format("Too many pending CallPython calls ({}); '{}' rejected.", kMaxPending, a_fn));
					return RE::BSScript::LatentStatus::kFailed;
				}
				Pending p;
				p.stackId = a_stack;
				p.kind = a_kind;
				p.started = std::chrono::steady_clock::now();
				p.function = a_fn;
				g_pending[callId] = std::move(p);
			}
			Engine::EventBridge::GetSingleton()->EmitSyntheticEvent("_spf_python_call", "papyrus",
				nlohmann::json{ { "call_id", callId }, { "function", std::move(a_fn) }, { "args", std::move(args) } });
			return RE::BSScript::LatentStatus::kStarted;
		}

		template <Kind K>
		RE::BSScript::LatentStatus Latent(RE::BSScript::Internal::VirtualMachine*, RE::VMStackID a_stack,
			RE::StaticFunctionTag*, std::string a_fn, std::string a_argsJson)
		{
			return Start(a_stack, K, std::move(a_fn), std::move(a_argsJson));
		}

		// Posts the answer to the game thread. The pending entry is removed only once the post
		// succeeded; if the dispatcher queue is full the entry stays "answered" and SweepTimeouts
		// retries, so the Papyrus stack is never orphaned.
		bool Deliver(RE::VMStackID a_stack, Kind a_kind, bool a_ok, nlohmann::json a_val)
		{
			return Engine::GameThreadDispatcher::GetSingleton()->PostMutation(
				"PythonCallReturn",
				[a_stack, a_kind, a_ok, val = std::move(a_val)]() { ReturnValue(a_stack, a_kind, a_ok, val); });
		}
	}

	void PythonCall::Register(RE::BSScript::IVirtualMachine* a_vm)
	{
		a_vm->RegisterLatentFunction<RE::BSFixedString>("CallPython", "SPF_Bridge", Latent<Kind::kJson>);
		a_vm->RegisterLatentFunction<RE::BSFixedString>("CallPythonString", "SPF_Bridge", Latent<Kind::kString>);
		a_vm->RegisterLatentFunction<std::int32_t>("CallPythonInt", "SPF_Bridge", Latent<Kind::kInt>);
		a_vm->RegisterLatentFunction<float>("CallPythonFloat", "SPF_Bridge", Latent<Kind::kFloat>);
		a_vm->RegisterLatentFunction<bool>("CallPythonBool", "SPF_Bridge", Latent<Kind::kBool>);
		a_vm->RegisterLatentFunction<RE::TESForm*>("CallPythonForm", "SPF_Bridge", Latent<Kind::kForm>);
		logger::info("[Papyrus] Registered 6 SPF_Bridge.CallPython* latent functions.");
	}

	bool PythonCall::Complete(const std::string& a_callId, bool a_ok, const std::string& a_resultJson)
	{
		nlohmann::json val;
		try {
			val = a_resultJson.empty() ? nlohmann::json(nullptr) : nlohmann::json::parse(a_resultJson);
		} catch (...) {
			val = a_resultJson;
		}
		Pending p;
		{
			std::scoped_lock lk(g_mutex);
			const auto it = g_pending.find(a_callId);
			if (it == g_pending.end() || it->second.answered) return false;
			it->second.answered = true;
			it->second.ok = a_ok;
			it->second.result = val;
			p = it->second;
		}
		if (Deliver(p.stackId, p.kind, a_ok, std::move(val))) {
			std::scoped_lock lk(g_mutex);
			g_pending.erase(a_callId);
		}
		return true;
	}

	void PythonCall::SweepTimeouts(std::chrono::milliseconds a_timeout)
	{
		std::vector<std::pair<std::string, Pending>> due;
		{
			std::scoped_lock lk(g_mutex);
			const auto now = std::chrono::steady_clock::now();
			for (auto& [id, p] : g_pending) {
				if (p.answered || now - p.started > a_timeout) {
					due.emplace_back(id, p);
				}
			}
		}
		for (auto& [id, p] : due) {
			if (!p.answered) {
				Core::Diagnostics::GetSingleton()->Record("warn", "PythonCall",
					std::format("SPF_Bridge.CallPython('{}') timed out; returning default value.", p.function));
			}
			if (Deliver(p.stackId, p.kind, p.answered && p.ok, p.answered ? p.result : nlohmann::json(nullptr))) {
				std::scoped_lock lk(g_mutex);
				g_pending.erase(id);
			}
		}
	}

	void PythonCall::ClearOnRevert()
	{
		// Stacks of the previous session are gone; never answer them.
		std::scoped_lock lk(g_mutex);
		g_pending.clear();
	}

	std::size_t PythonCall::PendingCount()
	{
		std::scoped_lock lk(g_mutex);
		return g_pending.size();
	}
}
