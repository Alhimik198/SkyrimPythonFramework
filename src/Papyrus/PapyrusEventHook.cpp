#include "Papyrus/PapyrusEventHook.h"

#include "Core/Diagnostics.h"
#include "Core/StringUtils.h"
#include "Engine/EventBridge.h"
#include "Engine/GameThreadDispatcher.h"
#include "Papyrus/PapyrusBridge.h"

namespace SPF::Papyrus
{
	namespace
	{
		thread_local int g_hookDepth = 0;

		struct SendEventHook
		{
			static void thunk(RE::BSScript::Internal::VirtualMachine* a_vm, RE::VMHandle a_handle,
				const RE::BSFixedString& a_name, RE::BSScript::IFunctionArguments* a_args)
			{
				PapyrusEventHook::GetSingleton()->OnEvent(a_handle, a_name, a_args, false);
				orig(a_vm, a_handle, a_name, a_args);
			}
			static inline REL::Relocation<decltype(thunk)> orig;
		};

		struct SendEventAllHook
		{
			static void thunk(RE::BSScript::Internal::VirtualMachine* a_vm,
				const RE::BSFixedString& a_name, RE::BSScript::IFunctionArguments* a_args)
			{
				PapyrusEventHook::GetSingleton()->OnEvent(0, a_name, a_args, true);
				orig(a_vm, a_name, a_args);
			}
			static inline REL::Relocation<decltype(thunk)> orig;
		};
	}

	PapyrusEventHook* PapyrusEventHook::GetSingleton()
	{
		static PapyrusEventHook singleton;
		return &singleton;
	}

	bool PapyrusEventHook::Install()
	{
		if (installed_.exchange(true, std::memory_order_acq_rel)) {
			return true;
		}
		REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_BSScript__Internal__VirtualMachine[0] };
		SendEventHook::orig = vtbl.write_vfunc(0x24, SendEventHook::thunk);
		SendEventAllHook::orig = vtbl.write_vfunc(0x25, SendEventAllHook::thunk);
		logger::info("[PapyrusEventHook] Hooked VirtualMachine::SendEvent / SendEventAll.");
		return true;
	}

	void PapyrusEventHook::SetFilter(std::vector<std::string> a_names)
	{
		std::unordered_set<std::string, StringHash, std::equal_to<>> next;
		bool                            wildcard = false;
		for (auto& n : a_names) {
			auto lowered = Core::ToLowerAscii(n);
			if (lowered == "*") {
				wildcard = true;
			} else if (!lowered.empty()) {
				next.insert(std::move(lowered));
			}
		}
		{
			std::unique_lock lk(filterMutex_);
			filter_ = std::move(next);
			wildcard_.store(wildcard, std::memory_order_release);
			anySubscribed_.store(wildcard || !filter_.empty(), std::memory_order_release);
		}
	}

	bool PapyrusEventHook::Matches(std::string_view a_lowerName) const
	{
		if (wildcard_.load(std::memory_order_acquire)) return true;
		std::shared_lock lk(filterMutex_);
		return filter_.contains(a_lowerName);
	}

	void PapyrusEventHook::OnEvent(
		RE::VMHandle a_handle, const RE::BSFixedString& a_name, RE::BSScript::IFunctionArguments* a_args, bool a_all)
	{
		if (!anySubscribed_.load(std::memory_order_acquire) || g_hookDepth > 0 || a_name.empty()) {
			return;
		}
		// Lower-case into a stack buffer: the filter check allocates nothing.
		const std::string_view rawName{ a_name.c_str(), a_name.size() };
		if (rawName.size() >= 128) {
			return;
		}
		char lowerBuf[128];
		for (std::size_t i = 0; i < rawName.size(); ++i) {
			const char ch = rawName[i];
			lowerBuf[i] = (ch >= 'A' && ch <= 'Z') ? static_cast<char>(ch - 'A' + 'a') : ch;
		}
		const std::string_view lowered{ lowerBuf, rawName.size() };
		if (!Matches(lowered)) {
			return;
		}
		++g_hookDepth;
		try {
			nlohmann::json payload{
				{ "event", std::string(a_name.c_str()) },
				{ "broadcast", a_all },
				{ "vm_handle", a_handle },
			};
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
			payload["form_id"] = 0;
			if (policy && a_handle != 0 && a_handle != policy->EmptyHandle()) {
				const auto formType = static_cast<RE::VMTypeID>(RE::FormType::None);
				if (policy->HandleIsType(formType, a_handle) && policy->IsHandleObjectAvailable(a_handle)) {
					if (auto* form = static_cast<RE::TESForm*>(policy->GetObjectForHandle(formType, a_handle)); form) {
						payload["form_id"] = form->GetFormID();
					}
				}
			}
			nlohmann::json args = nlohmann::json::array();
			// Packing arguments uses the engine's per-thread scrap heap; only do it on the game
			// thread. Events sent from other threads (other plugins' workers) arrive without args.
			const bool onGameThread = Engine::GameThreadDispatcher::GetSingleton()->IsOnGameThread();
			payload["args_available"] = onGameThread && a_args != nullptr;
			if (a_args && onGameThread) {
				RE::BSScrapArray<RE::BSScript::Variable> vars;
				if ((*a_args)(vars)) {
					for (std::uint32_t i = 0; i < vars.size(); ++i) {
						args.push_back(PapyrusBridge::VariableToJson(vars[i]));
					}
				}
			}
			payload["args"] = std::move(args);
			Engine::EventBridge::GetSingleton()->EmitSyntheticEvent("papyrus:" + std::string(lowered), "papyrus_vm", std::move(payload));
			forwarded_.fetch_add(1, std::memory_order_relaxed);
		} catch (const std::exception& e) {
			Core::Diagnostics::GetSingleton()->Record("warn", "PapyrusEventHook", e.what());
		} catch (...) {
		}
		--g_hookDepth;
	}
}
