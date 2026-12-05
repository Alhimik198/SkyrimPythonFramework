#include "Papyrus/PythonCall.h"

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
		};

		std::mutex                               g_mutex;
		std::unordered_map<std::string, Pending> g_pending;
		std::atomic<std::uint64_t>               g_seq{ 0 };

		void ReturnValue(RE::VMStackID a_stack, Kind a_kind, bool a_ok, const nlohmann::json& a_val)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm) return;
			const auto& v = a_ok ? a_val : nlohmann::json(nullptr);
			switch (a_kind) {
			case Kind::kInt:
				vm->ReturnLatentResult<std::int32_t>(a_stack, v.is_number() ? static_cast<std::int32_t>(v.get<double>()) : (v.is_boolean() && v.get<bool>() ? 1 : 0));
				break;
			case Kind::kFloat:
				vm->ReturnLatentResult<float>(a_stack, v.is_number() ? v.get<float>() : 0.0f);
				break;
			case Kind::kBool:
				vm->ReturnLatentResult<bool>(a_stack, v.is_boolean() ? v.get<bool>() : (v.is_number() ? v.get<double>() != 0.0 : (v.is_string() ? !v.get<std::string>().empty() : false)));
				break;
			case Kind::kString:
				vm->ReturnLatentResult<RE::BSFixedString>(a_stack, RE::BSFixedString(v.is_string() ? v.get<std::string>() : (v.is_null() ? std::string{} : v.dump())));
				break;
			case Kind::kForm:
			{
				RE::FormID fid = 0;
				if (v.is_number_unsigned() || (v.is_number_integer() && v.get<std::int64_t>() > 0)) fid = v.get<RE::FormID>();
				else if (v.is_object() && v.contains("form_id") && v["form_id"].is_number()) fid = v["form_id"].get<RE::FormID>();
				vm->ReturnLatentResult<RE::TESForm*>(a_stack, fid ? RE::TESForm::LookupByID(fid) : nullptr);
				break;
			}
			default:
				vm->ReturnLatentResult<RE::BSFixedString>(a_stack, RE::BSFixedString(a_ok ? v.dump() : std::string{}));
				break;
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
					if (!args.is_array()) args = nlohmann::json::array({ args });
				} catch (...) {
					args = nlohmann::json::array({ a_argsJson });  // raw string argument
				}
			}
			const auto callId = std::format("pc:{}", g_seq.fetch_add(1) + 1);
			{
				std::scoped_lock lk(g_mutex);
				g_pending[callId] = Pending{ a_stack, a_kind, std::chrono::steady_clock::now(), a_fn };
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

		void Deliver(RE::VMStackID a_stack, Kind a_kind, bool a_ok, nlohmann::json a_val)
		{
			// ReturnLatentResult is executed on the game thread (thread-safe w.r.t. the VM).
			Engine::GameThreadDispatcher::GetSingleton()->PostMutation(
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
		Pending p;
		{
			std::scoped_lock lk(g_mutex);
			const auto it = g_pending.find(a_callId);
			if (it == g_pending.end()) return false;
			p = it->second;
			g_pending.erase(it);
		}
		nlohmann::json val;
		try {
			val = a_resultJson.empty() ? nlohmann::json(nullptr) : nlohmann::json::parse(a_resultJson);
		} catch (...) {
			val = a_resultJson;
		}
		Deliver(p.stackId, p.kind, a_ok, std::move(val));
		return true;
	}

	void PythonCall::SweepTimeouts(std::chrono::milliseconds a_timeout)
	{
		std::vector<Pending> stale;
		{
			std::scoped_lock lk(g_mutex);
			const auto now = std::chrono::steady_clock::now();
			for (auto it = g_pending.begin(); it != g_pending.end();) {
				if (now - it->second.started > a_timeout) {
					stale.push_back(it->second);
					it = g_pending.erase(it);
				} else {
					++it;
				}
			}
		}
		for (const auto& p : stale) {
			Core::Diagnostics::GetSingleton()->Record("warn", "PythonCall",
				std::format("SPF_Bridge.CallPython('{}') timed out; returning default value.", p.function));
			Deliver(p.stackId, p.kind, false, nullptr);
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
