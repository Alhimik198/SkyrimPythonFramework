#include "Engine/CombatHook.h"
#include "Core/Diagnostics.h"
#include "Engine/CombatRuleEngine.h"
#include "Engine/EventBridge.h"
#include "Engine/NpcControl.h"

namespace SPF::Engine
{
	namespace
	{
		thread_local int s_combatHookDepth = 0;

		struct DepthGuard
		{
			int prev;
			DepthGuard() noexcept : prev(s_combatHookDepth) { ++s_combatHookDepth; }
			~DepthGuard() noexcept { --s_combatHookDepth; }
		};

		std::uint64_t NowEpochMs() noexcept
		{
			const auto now = std::chrono::system_clock::now().time_since_epoch();
			return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
		}
	}

	CombatHook* CombatHook::GetSingleton()
	{
		static CombatHook instance;
		return &instance;
	}

	void CombatHook::Install()
	{
		if (installed_.exchange(true, std::memory_order_acq_rel)) {
			return;
		}
		if (REL::Module::IsVR()) {
			logger::warn("[CombatHook] Skyrim VR detected; vtable slot 0x104 skipped.");
			installed_.store(false, std::memory_order_release);
			return;
		}

		try {
			REL::Relocation<std::uintptr_t> charVt{ RE::Character::VTABLE[0] };
			CharacterDamageHook::orig = charVt.write_vfunc(0x104, CharacterDamageHook::thunk);

			REL::Relocation<std::uintptr_t> pcVt{ RE::PlayerCharacter::VTABLE[0] };
			PlayerDamageHook::orig = pcVt.write_vfunc(0x104, PlayerDamageHook::thunk);

			logger::info("[CombatHook] Installed pre-damage HandleHealthDamage vfunc hooks (slot 0x104).");
		} catch (const std::exception& e) {
			installed_.store(false, std::memory_order_release);
			logger::error("[CombatHook] Install failed: {}", e.what());
			Core::Diagnostics::GetSingleton()->Record("error", "CombatHook", e.what());
		}
	}

	bool CombatHook::IsInstalled() const noexcept
	{
		return installed_.load(std::memory_order_acquire);
	}

	template <typename HookT>
	void CombatHook::ProcessHealthDamage(RE::Actor* a_this, RE::Actor* a_attacker, float a_damage)
	{
		const DepthGuard guard;
		float            effectiveDamage = a_damage;

		// Skyrim passes negative values to HandleHealthDamage for health damage (-damage).
		if (guard.prev == 0 && a_this && std::isfinite(a_damage) && a_damage < 0.0f) {
			const std::uint32_t targetId = a_this->GetFormID();
			const std::uint32_t attackerId = a_attacker ? a_attacker->GetFormID() : 0;
			const float         incoming = -a_damage;

			const auto res = CombatRuleEngine::GetSingleton()->Evaluate(
				targetId,
				attackerId,
				incoming,
				NowEpochMs());

			if (EventBridge::GetSingleton()->IsNativeEventSubscribed(EventBridge::kPreHealthDamage)) {
				EventBridge::GetSingleton()->EmitSyntheticEvent(
					"pre_health_damage",
					"native_hook",
					nlohmann::json{
						{ "target_id", targetId },
						{ "attacker_id", attackerId },
						{ "target_is_player", targetId == 0x14 },
						{ "attacker_is_player", attackerId == 0x14 },
						{ "original_damage", incoming },
						{ "final_damage", res.finalDamage },
						{ "cancelled", res.cancelled },
						{ "matched_rules", res.matchedRuleIds }
					});
			}

			if (res.cancelled) {
				return;
			}
			effectiveDamage = -res.finalDamage;
		}

		if (a_this) NpcControl::HoldGuard(a_this);
		if (HookT::orig.address() != 0) {
			HookT::orig(a_this, a_attacker, effectiveDamage);
		}
	}

	void CombatHook::CharacterDamageHook::thunk(RE::Actor* a_this, RE::Actor* a_attacker, float a_damage)
	{
		ProcessHealthDamage<CharacterDamageHook>(a_this, a_attacker, a_damage);
	}

	void CombatHook::PlayerDamageHook::thunk(RE::Actor* a_this, RE::Actor* a_attacker, float a_damage)
	{
		ProcessHealthDamage<PlayerDamageHook>(a_this, a_attacker, a_damage);
	}
}
