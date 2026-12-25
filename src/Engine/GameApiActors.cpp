#include "GameApiShared.h"
#include "Core/StringUtils.h"
#include "Engine/GameThreadDispatcher.h"
#include "Engine/NpcControl.h"
#include "Engine/ObjectHandle.h"

namespace SPF::Engine
{
	using namespace Shared;

	namespace
	{
		class EffectCollector final : public RE::MagicTarget::ForEachActiveEffectVisitor
		{
		public:
			explicit EffectCollector(std::vector<ActiveEffectSnapshot>& a_out, std::size_t a_limit) :
				out_(a_out), limit_(a_limit) {}

			RE::BSContainer::ForEachResult Accept(RE::ActiveEffect* a_effect) override
			{
				if (out_.size() >= limit_) return RE::BSContainer::ForEachResult::kStop;
				if (!a_effect) return RE::BSContainer::ForEachResult::kContinue;

				ActiveEffectSnapshot snap;
				if (const auto* base = a_effect->GetBaseObject(); base) {
					snap.baseEffectFormId = base->GetFormID();
					if (const char* ed = base->GetFormEditorID(); ed) snap.baseEffectEditorId = ed;
					if (const char* nm = base->GetFullName(); nm) snap.name = nm;
				}
				if (a_effect->spell) {
					snap.spellFormId = a_effect->spell->GetFormID();
				}
				snap.magnitude = a_effect->GetMagnitude();
				snap.duration = a_effect->duration;
				snap.elapsedSeconds = a_effect->elapsedSeconds;
				snap.inactive = a_effect->flags.any(RE::ActiveEffect::Flag::kInactive);
				snap.dispelled = a_effect->flags.any(RE::ActiveEffect::Flag::kDispelled);
				out_.push_back(std::move(snap));
				return RE::BSContainer::ForEachResult::kContinue;
			}

		private:
			std::vector<ActiveEffectSnapshot>& out_;
			std::size_t                        limit_;
		};

		// Vanilla ActorBase.SetEssential / SetProtected enforce mutual exclusion between the two
		// flags, update save change flags via SetFlagBit, and should not overwrite shared templates
		// when called on a non-unique Actor reference.
		void ApplyActorProtectionFlag(RE::FormID a_actorOrNpcId, bool a_isEssentialFlag, bool a_value)
		{
			const auto actorTargetBit = a_isEssentialFlag
				? RE::Actor::BOOL_FLAGS::kEssential
				: RE::Actor::BOOL_FLAGS::kProtected;
			const auto actorOppBit = a_isEssentialFlag
				? RE::Actor::BOOL_FLAGS::kProtected
				: RE::Actor::BOOL_FLAGS::kEssential;
			const auto baseTargetFlag = a_isEssentialFlag
				? RE::ACTOR_BASE_DATA::Flag::kEssential
				: RE::ACTOR_BASE_DATA::Flag::kProtected;
			const auto baseOppFlag = a_isEssentialFlag
				? RE::ACTOR_BASE_DATA::Flag::kProtected
				: RE::ACTOR_BASE_DATA::Flag::kEssential;

			RE::TESNPC* npcToUpdate = nullptr;
			if (auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorOrNpcId); actor) {
				NpcControl::SetGuard(actor, a_isEssentialFlag, a_value);
				auto& flags = actor->GetActorRuntimeData().boolFlags;
				if (a_value) {
					flags.set(actorTargetBit);
					flags.reset(actorOppBit);
				} else {
					flags.reset(actorTargetBit);
				}
				if (auto* baseNpc = actor->GetActorBase(); baseNpc && baseNpc->IsUnique()) {
					npcToUpdate = baseNpc;
				}
			} else {
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_actorOrNpcId);
				npcToUpdate = (form && !form->IsDeleted()) ? form->As<RE::TESNPC>() : nullptr;
			}

			if (npcToUpdate) {
				npcToUpdate->SetFlagBit(baseTargetFlag, a_value, true);
				if (a_value) {
					npcToUpdate->SetFlagBit(baseOppFlag, false, true);
				}
			}
		}
	}

	std::optional<ActorSnapshot> GameApi::GetPlayerSnapshot()
	{
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<ActorSnapshot>(
			"GetPlayerSnapshot",
			[]() -> ActorSnapshot {
				auto snap = BuildActorSnapshot(RE::PlayerCharacter::GetSingleton());
				return snap.value_or(ActorSnapshot{});
			});
	}

	std::optional<ActorSnapshot> GameApi::GetActorSnapshot(RE::FormID a_formId)
	{
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<ActorSnapshot>(
			"GetActorSnapshot",
			[a_formId]() -> ActorSnapshot {
				auto snap = BuildActorSnapshot(ObjectHandle::ResolveActorByIdOnGameThread(a_formId));
				return snap.value_or(ActorSnapshot{});
			});
	}

	std::optional<ActorExtendedSnapshot> GameApi::GetActorExtendedSnapshot(RE::FormID a_formId)
	{
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<ActorExtendedSnapshot>(
			"GetActorExtendedSnapshot",
			[a_formId]() -> ActorExtendedSnapshot {
				ActorExtendedSnapshot out;
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_formId);
				if (!actor || actor->IsDeleted()) return out;

				out.valid = true;
				out.formId = actor->GetFormID();

				if (const auto* race = actor->GetRace(); race) {
					const auto id = ObjectHandle::DescribeFormOnGameThread(race);
					out.raceFormId = id.formId;
					out.raceEditorId = id.editorId;
					out.raceName = id.name;
					AppendKeywordForm(race, out.keywords, 64);
				}

				if (const auto* base = actor->GetActorBase(); base) {
					AppendKeywordForm(base, out.keywords, 64);
				}

				actor->VisitFactions([&](RE::TESFaction* a_faction, std::int8_t a_rank) {
					if (out.factions.size() >= 64) return true;
					if (!a_faction) return false;
					const auto id = ObjectHandle::DescribeFormOnGameThread(a_faction);
					out.factions.push_back(FactionRankSnapshot{ id.formId, id.editorId, id.name, a_rank, a_faction->IsVendor() });
					return false;
				});

				if (auto* mt = actor->AsMagicTarget(); mt) {
					EffectCollector collector(out.activeEffects, 64);
					mt->VisitEffects(collector);
				}

				if (const auto* pkg = actor->GetCurrentPackage(); pkg) {
					out.currentPackageFormId = pkg->GetFormID();
					if (const char* ed = pkg->GetFormEditorID(); ed) out.currentPackageEditorId = ed;
				}
				if (const auto target = actor->GetActorRuntimeData().currentCombatTarget.get(); target) {
					out.combatTargetFormId = target->GetFormID();
				}

				const auto& rt = actor->GetActorRuntimeData();
				out.isAlarmed = actor->IsAlarmed();
				out.isChild = actor->IsChild();
				out.isInWater = actor->IsInWater();
				out.isSwimming = actor->AsActorState()->IsSwimming();
				out.isAiEnabled = actor->IsAIEnabled();
				out.isAttacking = actor->IsAttacking();
				out.isBlocking = actor->IsBlocking();
				out.isCasting = actor->IsCasting(nullptr);
				out.isGhost = actor->IsGhost();
				// Actor::IsInBleedout has no AE address in CommonLib (RELOCATION_ID(48461, 0)) -> CTD on 1.6.x.
				out.isInBleedout = actor->AsActorState()->GetLifeState() == RE::ACTOR_LIFE_STATE::kBleedout;
				out.isOnMount = actor->IsOnMount();
				out.isOverEncumbered = actor->IsOverEncumbered();
				out.isStaggering = actor->IsStaggering();
				out.isTrespassing = actor->IsTrespassing();
				out.isMovementBlocked = rt.boolFlags.all(RE::Actor::BOOL_FLAGS::kMovementBlocked);
				out.canTalkToPlayer = actor->CanTalkToPlayer();

				if (const auto* cf = actor->GetCrimeFaction(); cf) {
					out.crimeFactionFormId = cf->GetFormID();
					if (const char* ed = cf->GetFormEditorID(); ed) out.crimeFactionEditorId = ed;
				}
				if (const auto* rh = actor->GetEquippedObject(false); rh) {
					out.equippedRightFormId = rh->GetFormID();
				}
				if (const auto* lh = actor->GetEquippedObject(true); lh) {
					out.equippedLeftFormId = lh->GetFormID();
				}
				if (const auto* ammo = actor->GetCurrentAmmo(); ammo) {
					out.currentAmmoFormId = ammo->GetFormID();
				}
				if (const auto* shout = actor->GetCurrentShout(); shout) {
					out.currentShoutFormId = shout->GetFormID();
				}
				RE::NiPointer<RE::Actor> mount;
				if (actor->GetMount(mount) && mount) {
					out.mountFormId = mount->GetFormID();
				}
				if (const auto cmd = actor->GetCommandingActor(); cmd) {
					out.commandingActorFormId = cmd->GetFormID();
				}
				if (const auto furnHandle = actor->GetOccupiedFurniture(); furnHandle) {
					if (const auto furnPtr = furnHandle.get(); furnPtr) {
						out.occupiedFurnitureRefId = furnPtr->GetFormID();
						if (const auto* base = furnPtr->GetBaseObject(); base) {
							out.occupiedFurnitureBaseId = base->GetFormID();
							if (const char* ed = base->GetFormEditorID(); ed) {
								out.occupiedFurnitureEditorId = ed;
							}
						}
					}
				}
				if (const auto* loc = actor->GetCurrentLocation(); loc) {
					out.currentLocationFormId = loc->GetFormID();
					if (const char* nm = loc->GetFullName(); nm) {
						out.currentLocationName = nm;
					}
				}

				return out;
			});
	}

	std::optional<bool> GameApi::HasPerk(RE::FormID a_actorId, RE::FormID a_perkId)
	{
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<bool>(
			"HasPerk",
			[a_actorId, a_perkId]() -> bool {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_perkId);
				auto* perk = form ? form->As<RE::BGSPerk>() : nullptr;
				return actor && perk && actor->HasPerk(perk);
			});
	}

	std::optional<bool> GameApi::HasSpell(RE::FormID a_actorId, RE::FormID a_spellId)
	{
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<bool>(
			"HasSpell",
			[a_actorId, a_spellId]() -> bool {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_spellId);
				auto* spell = form ? form->As<RE::SpellItem>() : nullptr;
				return actor && spell && actor->HasSpell(spell);
			});
	}

	std::optional<bool> GameApi::HasKeyword(RE::FormID a_actorId, std::string_view a_keywordEditorId)
	{
		std::string kwName(a_keywordEditorId);
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<bool>(
			"HasKeyword",
			[a_actorId, kwName = std::move(kwName)]() -> bool {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				if (!actor || kwName.empty()) return false;
				if (const auto* kw = RE::TESForm::LookupByEditorID<RE::BGSKeyword>(kwName); kw) {
					if (actor->HasKeyword(kw)) return true;
				}
				if (const auto* base = actor->GetActorBase(); base && base->HasKeywordString(kwName)) {
					return true;
				}
				if (const auto* race = actor->GetRace(); race && race->HasKeywordString(kwName)) {
					return true;
				}
				return false;
			});
	}

	std::optional<std::int32_t> GameApi::GetDetectionLevel(RE::FormID a_observerId, RE::FormID a_targetId)
	{
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<std::int32_t>(
			"GetDetectionLevel",
			[a_observerId, a_targetId]() -> std::int32_t {
				auto* observer = ObjectHandle::ResolveActorByIdOnGameThread(a_observerId);
				auto* target = ObjectHandle::ResolveActorByIdOnGameThread(a_targetId);
				if (!observer || !target) return -1;
				return observer->RequestDetectionLevel(target);
			});
	}

	std::optional<float> GameApi::GetGraphVariableFloat(RE::FormID a_actorId, std::string_view a_varName)
	{
		std::string var(a_varName);
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<float>(
			"GetGraphVariableFloat",
			[a_actorId, var = std::move(var)]() -> float {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				float val = 0.0f;
				if (actor && !var.empty()) {
					actor->GetGraphVariableFloat(RE::BSFixedString(var), val);
				}
				return val;
			});
	}

	std::optional<std::int32_t> GameApi::GetGraphVariableInt(RE::FormID a_actorId, std::string_view a_varName)
	{
		std::string var(a_varName);
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<std::int32_t>(
			"GetGraphVariableInt",
			[a_actorId, var = std::move(var)]() -> std::int32_t {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				std::int32_t val = 0;
				if (actor && !var.empty()) {
					actor->GetGraphVariableInt(RE::BSFixedString(var), val);
				}
				return val;
			});
	}

	std::optional<bool> GameApi::GetGraphVariableBool(RE::FormID a_actorId, std::string_view a_varName)
	{
		std::string var(a_varName);
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<bool>(
			"GetGraphVariableBool",
			[a_actorId, var = std::move(var)]() -> bool {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				bool val = false;
				if (actor && !var.empty()) {
					actor->GetGraphVariableBool(RE::BSFixedString(var), val);
				}
				return val;
			});
	}

	std::optional<ActorValueSnapshot> GameApi::GetActorValue(RE::FormID a_formId, std::string_view a_avName)
	{
		const auto avOpt = ParseActorValueName(a_avName);
		if (!avOpt) return std::nullopt;
		const auto avEnum = *avOpt;
		std::string canonName(a_avName);

		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<ActorValueSnapshot>(
			"GetActorValue",
			[a_formId, avEnum, canonName = std::move(canonName)]() -> ActorValueSnapshot {
				ActorValueSnapshot out;
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_formId);
				if (!actor) return out;
				auto* owner = actor->AsActorValueOwner();
				if (!owner) return out;

				out.valid = true;
				out.name = canonName;
				out.current = owner->GetActorValue(avEnum);
				out.base = owner->GetBaseActorValue(avEnum);
				out.permanent = owner->GetPermanentActorValue(avEnum);
				out.max = actor->GetActorValueMax(avEnum);
				return out;
			});
	}

	bool GameApi::RestoreActorValue(RE::FormID a_formId, std::string a_avName, float a_amount)
	{
		const auto avOpt = ParseActorValueName(a_avName);
		if (!avOpt || !std::isfinite(a_amount)) return false;
		const auto avEnum = *avOpt;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"RestoreActorValue",
			[a_formId, avEnum, a_amount]() {
				if (auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_formId); actor) {
					if (auto* owner = actor->AsActorValueOwner(); owner) {
						owner->RestoreActorValue(avEnum, a_amount);
					}
				}
			});
	}

	bool GameApi::DamageActorValue(RE::FormID a_formId, std::string a_avName, float a_amount)
	{
		const auto avOpt = ParseActorValueName(a_avName);
		if (!avOpt || !std::isfinite(a_amount)) return false;
		const auto avEnum = *avOpt;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"DamageActorValue",
			[a_formId, avEnum, a_amount]() {
				if (auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_formId); actor) {
					if (auto* owner = actor->AsActorValueOwner(); owner) {
						NpcControl::WithGuard(actor, [&]() { owner->DamageActorValue(avEnum, a_amount); });
					}
				}
			});
	}

	bool GameApi::ModActorValue(RE::FormID a_formId, std::string a_avName, float a_amount)
	{
		const auto avOpt = ParseActorValueName(a_avName);
		if (!avOpt || !std::isfinite(a_amount)) return false;
		const auto avEnum = *avOpt;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"ModActorValue",
			[a_formId, avEnum, a_amount]() {
				if (auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_formId); actor) {
					if (auto* owner = actor->AsActorValueOwner(); owner) {
						// Vanilla Papyrus Actor.ModActorValue modifies kPermanent (edx=0), not kTemporary.
						owner->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kPermanent, avEnum, a_amount);
					}
				}
			});
	}

	bool GameApi::SetGraphVariableFloat(RE::FormID a_actorId, std::string a_varName, float a_value)
	{
		if (a_actorId == 0 || a_varName.empty() || !std::isfinite(a_value)) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetGraphVariableFloat",
			[a_actorId, var = std::move(a_varName), a_value]() {
				if (auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId); actor) {
					actor->SetGraphVariableFloat(RE::BSFixedString(var), a_value);
				}
			});
	}

	bool GameApi::SetGraphVariableInt(RE::FormID a_actorId, std::string a_varName, std::int32_t a_value)
	{
		if (a_actorId == 0 || a_varName.empty()) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetGraphVariableInt",
			[a_actorId, var = std::move(a_varName), a_value]() {
				if (auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId); actor) {
					actor->SetGraphVariableInt(RE::BSFixedString(var), a_value);
				}
			});
	}

	bool GameApi::SetGraphVariableBool(RE::FormID a_actorId, std::string a_varName, bool a_value)
	{
		if (a_actorId == 0 || a_varName.empty()) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetGraphVariableBool",
			[a_actorId, var = std::move(a_varName), a_value]() {
				if (auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId); actor) {
					actor->SetGraphVariableBool(RE::BSFixedString(var), a_value);
				}
			});
	}

	bool GameApi::SendAnimationEvent(RE::FormID a_actorId, std::string a_eventName)
	{
		if (a_actorId == 0 || a_eventName.empty()) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SendAnimationEvent",
			[a_actorId, ev = std::move(a_eventName)]() {
				if (auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId); actor) {
					actor->NotifyAnimationGraph(RE::BSFixedString(ev));
				}
			});
	}

	bool GameApi::EvaluatePackage(RE::FormID a_actorId, bool a_immediate, bool a_resetAI)
	{
		if (a_actorId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"EvaluatePackage",
			[a_actorId, a_immediate, a_resetAI]() {
				// Vanilla Actor.EvaluatePackage skips disabled actors (flags & 0x820).
				if (auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
					actor && !actor->IsDeleted() && !actor->IsDisabled()) {
					actor->EvaluatePackage(a_immediate, a_resetAI);
				}
			});
	}

	bool GameApi::StartCombat(RE::FormID a_actorId, RE::FormID a_targetId)
	{
		if (a_actorId == 0 || a_targetId == 0 || a_actorId == a_targetId) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"StartCombat",
			[a_actorId, a_targetId]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* target = ObjectHandle::ResolveActorByIdOnGameThread(a_targetId);
				// Vanilla Actor.StartCombat refuses player caster, dead/disabled actors, and actors
				// without an active AIProcess.
				if (!actor || !target || actor->IsDeleted() || target->IsDeleted() ||
					actor->IsPlayerRef() || actor->IsDead() || target->IsDead() ||
					actor->IsDisabled() || target->IsDisabled() ||
					!actor->GetActorRuntimeData().currentProcess ||
					!target->GetActorRuntimeData().currentProcess) {
					return;
				}
				actor->StartCombat(target);
			});
	}

	bool GameApi::StopCombat(RE::FormID a_actorId)
	{
		if (a_actorId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"StopCombat",
			[a_actorId]() {
				if (auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
					actor && !actor->IsDeleted()) {
					// Vanilla Actor.StopCombat sets CombatController::stoppedCombat before StopCombat().
					if (auto* cc = actor->GetActorRuntimeData().combatController; cc) {
						cc->stoppedCombat = true;
					}
					actor->StopCombat();
				}
			});
	}

	std::optional<std::int32_t> GameApi::GetFactionRank(RE::FormID a_actorId, RE::FormID a_factionId)
	{
		if (a_actorId == 0 || a_factionId == 0) return std::nullopt;
		struct RankResult
		{
			bool         valid{ false };
			std::int32_t rank{ -2 };
		};
		const auto res = GameThreadDispatcher::GetSingleton()->RunSyncQuery<RankResult>(
			"GetFactionRank",
			[a_actorId, a_factionId]() -> RankResult {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* faction = RE::TESForm::LookupByID<RE::TESFaction>(a_factionId);
				if (!actor || !faction) return RankResult{};
				return RankResult{ true, actor->GetFactionRank(faction, actor->IsPlayerRef()) };
			});
		if (!res || !res->valid) return std::nullopt;
		return res->rank;
	}

	bool GameApi::SetFactionRank(RE::FormID a_actorId, RE::FormID a_factionId, std::int8_t a_rank)
	{
		if (a_actorId == 0 || a_factionId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetFactionRank",
			[a_actorId, a_factionId, a_rank]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* faction = RE::TESForm::LookupByID<RE::TESFaction>(a_factionId);
				if (actor && faction) {
					actor->AddToFaction(faction, a_rank);
				}
			});
	}

	bool GameApi::RemoveFromFaction(RE::FormID a_actorId, RE::FormID a_factionId)
	{
		if (a_actorId == 0 || a_factionId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"RemoveFromFaction",
			[a_actorId, a_factionId]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* faction = RE::TESForm::LookupByID<RE::TESFaction>(a_factionId);
				if (actor && faction) {
					actor->RemoveFromFaction(faction);
				}
			});
	}

	bool GameApi::SetEssential(RE::FormID a_actorOrNpcId, bool a_essential)
	{
		if (a_actorOrNpcId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetEssential",
			[a_actorOrNpcId, a_essential]() {
				ApplyActorProtectionFlag(a_actorOrNpcId, true, a_essential);
			});
	}

	bool GameApi::SetProtected(RE::FormID a_actorOrNpcId, bool a_protected)
	{
		if (a_actorOrNpcId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetProtected",
			[a_actorOrNpcId, a_protected]() {
				ApplyActorProtectionFlag(a_actorOrNpcId, false, a_protected);
			});
	}
}
