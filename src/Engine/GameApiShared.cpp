#include "GameApiShared.h"

#include "Engine/ObjectHandle.h"

namespace SPF::Engine::Shared
{
	std::optional<ActorSnapshot> BuildActorSnapshot(RE::Actor* a_actor)
	{
		if (!a_actor || a_actor->IsDeleted()) return std::nullopt;

		ActorSnapshot snap;
		const auto    id = ObjectHandle::DescribeFormOnGameThread(a_actor);
		snap.formId = id.formId;
		snap.stableKey = ObjectHandle::MakeStableFormKey(a_actor);
		snap.editorId = id.editorId;
		if (const char* disp = a_actor->GetDisplayFullName(); disp && *disp) {
			snap.name = disp;
		} else {
			snap.name = id.name;
		}
		snap.level = a_actor->GetLevel();
		snap.isPlayer = a_actor->IsPlayerRef();
		snap.isDead = a_actor->IsDead();
		snap.isInCombat = a_actor->IsInCombat();
		snap.isSneaking = a_actor->IsSneaking();

		if (auto* av = a_actor->AsActorValueOwner(); av) {
			snap.health = av->GetActorValue(RE::ActorValue::kHealth);
			snap.maxHealth = a_actor->GetActorValueMax(RE::ActorValue::kHealth);
			snap.magicka = av->GetActorValue(RE::ActorValue::kMagicka);
			snap.maxMagicka = a_actor->GetActorValueMax(RE::ActorValue::kMagicka);
			snap.stamina = av->GetActorValue(RE::ActorValue::kStamina);
			snap.maxStamina = a_actor->GetActorValueMax(RE::ActorValue::kStamina);
		}

		const auto p = a_actor->GetPosition();
		snap.pos = Vec3{ p.x, p.y, p.z };
		const auto a = a_actor->GetAngle();
		snap.angle = Vec3{ a.x, a.y, a.z };

		if (auto* cell = a_actor->GetParentCell(); cell) {
			snap.cellFormId = cell->GetFormID();
			if (const char* cn = cell->GetName(); cn) snap.cellName = cn;
		}
		if (auto* ws = a_actor->GetWorldspace(); ws) {
			snap.worldspaceFormId = ws->GetFormID();
			if (const char* wn = ws->GetName(); wn) snap.worldspaceName = wn;
		}
		snap.goldCount = a_actor->GetGoldAmount();

		if (const auto* baseNpc = a_actor->GetActorBase(); baseNpc) {
			snap.baseFormId = baseNpc->GetFormID();
		}
		if (const auto* state = a_actor->AsActorState(); state) {
			snap.attackState = static_cast<std::uint32_t>(state->GetAttackState());
			snap.sitSleepState = static_cast<std::uint32_t>(state->GetSitSleepState());
			snap.weaponState = static_cast<std::uint32_t>(state->GetWeaponState());
			snap.lifeState = static_cast<std::uint32_t>(state->GetLifeState());
			snap.isWeaponDrawn = state->IsWeaponDrawn();
			snap.isRunning = state->IsRunning();
			snap.isSprinting = state->IsSprinting();
			snap.isSwimming = state->IsSwimming();
		}
		snap.isGuard = a_actor->IsGuard();
		snap.isPlayerTeammate = a_actor->IsPlayerTeammate();
		snap.isEssential = a_actor->IsEssential();
		snap.isProtected = a_actor->IsProtected();
		return snap;
	}

	NearbyRefSnapshot BuildNearbyRefSnapshot(RE::TESObjectREFR* a_ref, float a_distance)
	{
		NearbyRefSnapshot snap;
		if (!a_ref || a_ref->IsDeleted()) return snap;

		const auto* actor = a_ref->As<RE::Actor>();
		const auto  id = ObjectHandle::DescribeFormOnGameThread(a_ref);
		const auto  pos = a_ref->GetPosition();

		snap.formId = id.formId;
		snap.stableKey = ObjectHandle::MakeStableFormKey(a_ref);
		snap.editorId = id.editorId;
		if (const char* disp = a_ref->GetDisplayFullName(); disp && *disp) {
			snap.name = disp;
		} else {
			snap.name = id.name;
		}
		snap.formType = id.formType;
		snap.isActor = actor != nullptr;
		snap.isDead = actor ? actor->IsDead() : false;
		snap.distance = a_distance;
		snap.pos = Vec3{ pos.x, pos.y, pos.z };

		if (const auto* base = a_ref->GetBaseObject(); base) {
			snap.baseFormId = base->GetFormID();
			snap.baseFormType = static_cast<std::uint8_t>(base->GetFormType());
			if (const char* bed = base->GetFormEditorID(); bed) {
				snap.baseEditorId = bed;
			}
		}
		snap.isDisabled = a_ref->IsDisabled();
		snap.isLocked = a_ref->IsLocked();
		snap.is3dLoaded = a_ref->Is3DLoaded();
		return snap;
	}

	void AppendKeywordForm(const RE::BGSKeywordForm* a_kwForm, std::vector<std::string>& a_out, std::size_t a_limit)
	{
		if (!a_kwForm) return;
		for (const auto* kw : a_kwForm->GetKeywords()) {
			if (a_out.size() >= a_limit) break;
			if (!kw) continue;
			if (const char* ed = kw->GetFormEditorID(); ed && *ed) {
				if (std::find(a_out.begin(), a_out.end(), ed) == a_out.end()) {
					a_out.emplace_back(ed);
				}
			}
		}
	}
}
