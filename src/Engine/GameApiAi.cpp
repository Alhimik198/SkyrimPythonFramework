#include "Core/SessionManager.h"
#include "Engine/GameApi.h"
#include "Engine/GameThreadDispatcher.h"
#include "Engine/NpcControl.h"
#include "Engine/ObjectHandle.h"
#include "Papyrus/PapyrusBridge.h"

namespace SPF::Engine
{
	namespace
	{
		// Game-thread-only cache of original collision layers before SetRefCollision(false).
		std::uint64_t                                 g_savedCollisionGen{ 0 };
		std::unordered_map<RE::FormID, RE::COL_LAYER> g_savedCollisionLayers;

		RE::HighProcessData::HEAD_TRACK_TYPE ClampHeadTrackType(std::uint32_t a_type) noexcept
		{
			constexpr std::uint32_t kMaxType =
				static_cast<std::uint32_t>(RE::HighProcessData::HEAD_TRACK_TYPE::kDialogue);
			const auto clamped = std::min(a_type, kMaxType);
			return static_cast<RE::HighProcessData::HEAD_TRACK_TYPE>(clamped);
		}

		std::int32_t RelationshipLevelToRank(RE::BGSRelationship::RELATIONSHIP_LEVEL a_level) noexcept
		{
			// Skyrim rank mapping: Lover(0)->+4, Ally(1)->+3, ..., Acquaintance(4)->0, ..., Archnemesis(8)->-4
			return 4 - static_cast<std::int32_t>(a_level);
		}
	}

	std::optional<bool> GameApi::HasLineOfSight(RE::FormID a_observerId, RE::FormID a_targetId)
	{
		if (a_observerId == 0 || a_targetId == 0) return std::nullopt;
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<bool>(
			"HasLineOfSight",
			[a_observerId, a_targetId]() -> bool {
				auto* observer = ObjectHandle::ResolveActorByIdOnGameThread(a_observerId);
				auto* target = ObjectHandle::ResolveRefrByIdOnGameThread(a_targetId);
				if (!observer || !target || observer->IsDeleted() || target->IsDeleted()) {
					return false;
				}
				bool arg2 = false;
				return observer->HasLineOfSight(target, arg2);
			});
	}

	std::optional<bool> GameApi::IsHostileToActor(RE::FormID a_actorId, RE::FormID a_targetId)
	{
		if (a_actorId == 0 || a_targetId == 0) return std::nullopt;
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<bool>(
			"IsHostileToActor",
			[a_actorId, a_targetId]() -> bool {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* target = ObjectHandle::ResolveActorByIdOnGameThread(a_targetId);
				if (!actor || !target || actor->IsDeleted() || target->IsDeleted()) {
					return false;
				}
				return actor->IsHostileToActor(target);
			});
	}

	std::optional<std::int32_t> GameApi::GetRelationshipRank(RE::FormID a_actorId, RE::FormID a_targetId)
	{
		if (a_actorId == 0 || a_targetId == 0) return std::nullopt;
		struct RelResult
		{
			bool         valid{ false };
			std::int32_t rank{ 0 };
		};
		const auto res = GameThreadDispatcher::GetSingleton()->RunSyncQuery<RelResult>(
			"GetRelationshipRank",
			[a_actorId, a_targetId]() -> RelResult {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* target = ObjectHandle::ResolveActorByIdOnGameThread(a_targetId);
				if (!actor || !target) return RelResult{};
				auto* npc1 = actor->GetActorBase();
				auto* npc2 = target->GetActorBase();
				if (!npc1 || !npc2) return RelResult{};
				auto* rel = RE::BGSRelationship::GetRelationship(npc1, npc2);
				if (!rel) return RelResult{ true, 0 };
				return RelResult{ true, RelationshipLevelToRank(rel->level.get()) };
			});
		if (!res || !res->valid) return std::nullopt;
		return res->rank;
	}

	std::optional<std::int32_t> GameApi::GetFactionReaction(RE::FormID a_actorId, RE::FormID a_otherId)
	{
		if (a_actorId == 0 || a_otherId == 0) return std::nullopt;
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<std::int32_t>(
			"GetFactionReaction",
			[a_actorId, a_otherId]() -> std::int32_t {
				const auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto*       other = ObjectHandle::ResolveActorByIdOnGameThread(a_otherId);
				if (!actor || !other) return 0;
				return static_cast<std::int32_t>(actor->GetFactionReaction(other));
			});
	}

	std::optional<float> GameApi::GetHeadingAngle(RE::FormID a_refId, RE::FormID a_targetId, bool a_abs)
	{
		if (a_refId == 0 || a_targetId == 0) return std::nullopt;
		struct AngleResult
		{
			bool  valid{ false };
			float angle{ 0.0f };
		};
		const auto res = GameThreadDispatcher::GetSingleton()->RunSyncQuery<AngleResult>(
			"GetHeadingAngle",
			[a_refId, a_targetId, a_abs]() -> AngleResult {
				const auto* ref = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
				const auto* target = ObjectHandle::ResolveRefrByIdOnGameThread(a_targetId);
				if (!ref || !target) return AngleResult{};
				return AngleResult{ true, ref->GetHeadingAngle(target->GetPosition(), a_abs) };
			});
		if (!res || !res->valid) return std::nullopt;
		return res->angle;
	}

	std::optional<float> GameApi::GetDistance(RE::FormID a_refAId, RE::FormID a_refBId)
	{
		if (a_refAId == 0 || a_refBId == 0) return std::nullopt;
		struct DistResult
		{
			bool  valid{ false };
			float distance{ 0.0f };
		};
		const auto res = GameThreadDispatcher::GetSingleton()->RunSyncQuery<DistResult>(
			"GetDistance",
			[a_refAId, a_refBId]() -> DistResult {
				const auto* refA = ObjectHandle::ResolveRefrByIdOnGameThread(a_refAId);
				const auto* refB = ObjectHandle::ResolveRefrByIdOnGameThread(a_refBId);
				if (!refA || !refB) return DistResult{};
				return DistResult{ true, refA->GetPosition().GetDistance(refB->GetPosition()) };
			});
		if (!res || !res->valid) return std::nullopt;
		return res->distance;
	}

	std::optional<bool> GameApi::HasMagicEffectWithKeyword(RE::FormID a_actorId, std::string_view a_keywordEditorId)
	{
		if (a_actorId == 0 || a_keywordEditorId.empty()) return std::nullopt;
		std::string kwName(a_keywordEditorId);
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<bool>(
			"HasMagicEffectWithKeyword",
			[a_actorId, kwName = std::move(kwName)]() -> bool {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* kw = RE::TESForm::LookupByEditorID<RE::BGSKeyword>(kwName);
				if (!actor || !kw) return false;
				return actor->HasMagicEffectWithKeyword(kw);
			});
	}

	std::optional<RefDetailsSnapshot> GameApi::GetRefDetails(RE::FormID a_refId)
	{
		if (a_refId == 0) return std::nullopt;
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<RefDetailsSnapshot>(
			"GetRefDetails",
			[a_refId]() -> RefDetailsSnapshot {
				RefDetailsSnapshot out;
				auto*              refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
				if (!refr || refr->IsDeleted()) return out;

				const auto id = ObjectHandle::DescribeFormOnGameThread(refr);
				out.valid = true;
				out.formId = id.formId;
				out.stableKey = ObjectHandle::MakeStableFormKey(refr);
				out.editorId = id.editorId;
				out.formType = id.formType;
				if (const char* disp = refr->GetDisplayFullName(); disp && *disp) {
					out.name = disp;
				} else {
					out.name = id.name;
				}

				if (const auto* base = refr->GetBaseObject(); base) {
					out.baseFormId = base->GetFormID();
					if (const char* bed = base->GetFormEditorID(); bed) {
						out.baseEditorId = bed;
					}
				}

				const auto p = refr->GetPosition();
				out.pos = Vec3{ p.x, p.y, p.z };
				const auto a = refr->GetAngle();
				out.angle = Vec3{ a.x, a.y, a.z };
				if (const auto* sp = refr->extraList.GetByType<RE::ExtraStartingPosition>(); sp) {
					const auto& fp = sp->startPosition;
					// References made while playing carry an empty one: the middle of nowhere, not a home.
					out.hasStartPosition = !refr->IsDynamicForm() || fp.pos.SqrLength() > 0.0f;
					out.startPos = Vec3{ fp.pos.x, fp.pos.y, fp.pos.z };
					out.startAngle = Vec3{ fp.rot.x, fp.rot.y, fp.rot.z };
				}
				out.scale = refr->GetScale();

				if (const auto* cell = refr->GetParentCell(); cell) {
					out.cellFormId = cell->GetFormID();
				}
				if (const auto* ws = refr->GetWorldspace(); ws) {
					out.worldspaceFormId = ws->GetFormID();
				}
				if (const auto* loc = refr->GetCurrentLocation(); loc) {
					out.locationFormId = loc->GetFormID();
					if (const char* nm = loc->GetFullName(); nm) {
						out.locationName = nm;
					}
				}
				if (const auto* owner = refr->GetOwner(); owner) {
					out.ownerFormId = owner->GetFormID();
				}
				if (const auto* linked = refr->GetLinkedRef(nullptr); linked) {
					out.linkedRefFormId = linked->GetFormID();
				}
				if (const auto* teleport = refr->extraList.GetByType<RE::ExtraTeleport>(); teleport && teleport->teleportData) {
					if (const auto door = teleport->teleportData->linkedDoor.get()) out.leadsToFormId = door->GetFormID();
					const auto& there = teleport->teleportData->position;
					out.leadsToPos = Vec3{ there.x, there.y, there.z };
				}

				const auto* actor = refr->As<RE::Actor>();
				out.isActor = actor != nullptr;
				out.isDead = actor ? actor->IsDead() : false;
				out.isDisabled = refr->IsDisabled();
				out.is3dLoaded = refr->Is3DLoaded();
				out.isLocked = refr->IsLocked();
				out.lockLevel = static_cast<std::int32_t>(refr->GetLockLevel());
				out.isCrimeToActivate = refr->IsCrimeToActivate();
				out.isOffLimits = refr->IsOffLimits();
				out.hasQuestObject = refr->HasQuestObject();
				out.isActivationBlocked = refr->IsActivationBlocked();
				return out;
			});
	}

	std::optional<std::vector<FormSnapshot>> GameApi::GetFormList(RE::FormID a_listId, std::size_t a_limit)
	{
		if (a_listId == 0) return std::nullopt;
		const std::size_t clampedLimit = std::clamp<std::size_t>(a_limit, 1, 2048);
		struct ListResult
		{
			bool                      found{ false };
			std::vector<FormSnapshot> items;
		};
		const auto res = GameThreadDispatcher::GetSingleton()->RunSyncQuery<ListResult>(
			"GetFormList",
			[a_listId, clampedLimit]() -> ListResult {
				ListResult out;
				auto*      list = RE::TESForm::LookupByID<RE::BGSListForm>(a_listId);
				if (!list) return out;
				out.found = true;
				list->ForEachForm([&](RE::TESForm* a_form) {
					if (out.items.size() >= clampedLimit) {
						return RE::BSContainer::ForEachResult::kStop;
					}
					if (a_form) {
						out.items.push_back(BuildFormSnapshot(a_form));
					}
					return RE::BSContainer::ForEachResult::kContinue;
				});
				return out;
			});
		if (!res || !res->found) return std::nullopt;
		return res->items;
	}

	std::optional<bool> GameApi::FormListHasForm(RE::FormID a_listId, RE::FormID a_formId)
	{
		if (a_listId == 0 || a_formId == 0) return std::nullopt;
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<bool>(
			"FormListHasForm",
			[a_listId, a_formId]() -> bool {
				const auto* list = RE::TESForm::LookupByID<RE::BGSListForm>(a_listId);
				if (!list) return false;
				return list->HasForm(a_formId);
			});
	}

	std::optional<CrimeGoldSnapshot> GameApi::GetCrimeGold(RE::FormID a_factionId)
	{
		if (a_factionId == 0) return std::nullopt;
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<CrimeGoldSnapshot>(
			"GetCrimeGold",
			[a_factionId]() -> CrimeGoldSnapshot {
				CrimeGoldSnapshot out;
				const auto*       fac = RE::TESForm::LookupByID<RE::TESFaction>(a_factionId);
				if (!fac) return out;
				out.valid = true;
				out.factionFormId = fac->GetFormID();
				out.total = fac->GetCrimeGold();
				out.violent = fac->GetCrimeGoldViolent();
				out.nonViolent = fac->GetCrimeGoldNonViolent();
				out.isPlayerEnemy = fac->IsPlayerEnemy();
				out.isPlayerExpelled = fac->IsPlayerExpelled();
				return out;
			});
	}

	std::optional<PlayerExtraSnapshot> GameApi::GetPlayerExtra()
	{
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<PlayerExtraSnapshot>(
			"GetPlayerExtra",
			[]() -> PlayerExtraSnapshot {
				PlayerExtraSnapshot out;
				auto*               player = RE::PlayerCharacter::GetSingleton();
				if (!player) return out;
				out.valid = true;
				out.isGodMode = RE::PlayerCharacter::IsGodMode();
				out.isGrabbing = player->IsGrabbing();
				if (const auto grabbed = player->GetGrabbedRef(); grabbed) {
					out.grabbedRefFormId = grabbed->GetFormID();
				}
				if (const auto cmd = player->GetActorDoingPlayerCommand(); cmd) {
					out.commandActorFormId = cmd->GetFormID();
				}
				return out;
			});
	}

	// =========================================================================
	// Mutations: AI, Packages, Headtracking & Behavior Flags
	// =========================================================================

	bool GameApi::InitiateFlee(
		RE::FormID a_actorId,
		RE::FormID a_fleeFromId,
		bool       a_runOnce,
		bool       a_knows,
		bool       a_combatMode,
		float      a_fleeFromDist,
		float      a_fleeToDist)
	{
		if (a_actorId == 0 || a_fleeFromId == 0 ||
			!std::isfinite(a_fleeFromDist) || !std::isfinite(a_fleeToDist)) {
			return false;
		}
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"InitiateFlee",
			[a_actorId, a_fleeFromId, a_runOnce, a_knows, a_combatMode, a_fleeFromDist, a_fleeToDist]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* fleeFrom = ObjectHandle::ResolveRefrByIdOnGameThread(a_fleeFromId);
				if (actor && fleeFrom && !actor->IsDeleted() && !actor->IsDead() && !fleeFrom->IsDeleted()) {
					actor->InitiateFlee(
						fleeFrom,
						a_runOnce,
						a_knows,
						a_combatMode,
						nullptr,
						nullptr,
						std::max(10.0f, a_fleeFromDist),
						std::max(50.0f, a_fleeToDist));
				}
			});
	}

	bool GameApi::SetRunOncePackage(RE::FormID a_actorId, RE::FormID a_packageId)
	{
		if (a_actorId == 0 || a_packageId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetRunOncePackage",
			[a_actorId, a_packageId]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* pkg = RE::TESForm::LookupByID<RE::TESPackage>(a_packageId);
				if (actor && pkg && !actor->IsDeleted() && !actor->IsDead() && !actor->IsDisabled()) {
					if (auto* proc = actor->GetActorRuntimeData().currentProcess; proc) {
						proc->SetRunOncePackage(pkg, actor);
						actor->EvaluatePackage(true, false);
					}
				}
			});
	}

	bool GameApi::PutCreatedPackage(
		RE::FormID a_actorId,
		RE::FormID a_packageId,
		bool       a_tempPackage,
		bool       a_allowFromFurniture)
	{
		if (a_actorId == 0 || a_packageId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"PutCreatedPackage",
			[a_actorId, a_packageId, a_tempPackage, a_allowFromFurniture]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* pkg = RE::TESForm::LookupByID<RE::TESPackage>(a_packageId);
				if (actor && pkg && !actor->IsDeleted() && !actor->IsDead() && !actor->IsDisabled()) {
					// Static ESM/ESP packages MUST pass createdPackage=false so the engine never frees them.
					actor->PutCreatedPackage(pkg, a_tempPackage, false, a_allowFromFurniture);
					actor->EvaluatePackage(true, false);
				}
			});
	}

	bool GameApi::TravelToRef(RE::FormID a_actorId, RE::FormID a_targetId, float a_radius, std::uint8_t a_speed)
	{
		if (a_actorId == 0 || a_actorId == 0x14 || a_targetId == 0 || !std::isfinite(a_radius)) return false;
		// A package that saves do not see and that is taken back with everything else.
		if (auto* control = NpcControl::GetSingleton(); control->SupportedFacets() & NpcControl::kPackage) {
			return control->Travel(a_actorId, { .form = a_targetId },
				{ .radius = std::clamp(a_radius, 16.0f, 4096.0f), .speed = std::min<std::uint8_t>(a_speed, 3), .stopOnCombat = false }, {});
		}
		const auto radius = static_cast<std::uint32_t>(std::clamp(a_radius, 16.0f, 4096.0f));
		const auto speed = std::min<std::uint8_t>(a_speed, 3);
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"TravelToRef",
			[a_actorId, a_targetId, radius, speed]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* target = ObjectHandle::ResolveRefrByIdOnGameThread(a_targetId);
				if (!actor || !target || actor->IsDeleted() || actor->IsDead() || actor->IsDisabled() ||
					target->IsDeleted() || actor->IsPlayerRef()) {
					return;
				}
				auto* pkg = RE::TESPackage::CreatePackage(RE::PACKAGE_TYPE::kTravel);
				if (!pkg) {
					SKSE::log::warn("[GameApi] TravelToRef: CreatePackage(kTravel) returned null");
					return;
				}
				if (!pkg->packLoc) {
					// The engine allocates package parts on its heap; do the same so it can free them.
					auto* loc = RE::malloc<RE::PackageLocation>();
					if (!loc) return;
					std::memset(static_cast<void*>(loc), 0, sizeof(RE::PackageLocation));
					if (!SKSE::stl::emplace_vtable(loc)) { RE::free(loc); return; }
					pkg->packLoc = loc;
				}
				pkg->packLoc->locType = RE::PackageLocation::Type::kNearReference;
				pkg->packLoc->rad = radius;
				std::construct_at(&pkg->packLoc->data.refHandle, target->GetHandle());
				pkg->packData.packFlags.set(RE::PACKAGE_DATA::GeneralFlag::kCreated,
					RE::PACKAGE_DATA::GeneralFlag::kPreferredSpeed);
				pkg->packData.maxSpeed = static_cast<RE::PACKAGE_DATA::PreferredSpeed>(speed);
				// temp + created: the engine owns and frees it when the package ends or is replaced.
				actor->PutCreatedPackage(pkg, true, true, true);
				actor->EvaluatePackage(true, false);
			});
	}

	bool GameApi::ClearTravelPackage(RE::FormID a_actorId)
	{
		if (a_actorId == 0) return false;
		if (auto* control = NpcControl::GetSingleton(); control->SupportedFacets() & NpcControl::kPackage) {
			control->Release(a_actorId, NpcControl::kPackage, {}, false);
		}
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"ClearTravelPackage",
			[a_actorId]() {
				if (auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
					actor && !actor->IsDeleted() && !actor->IsPlayerRef()) {
					actor->EvaluatePackage(true, true);  // resetAI drops the temp package
				}
			});
	}

	bool GameApi::EndInterruptPackage(RE::FormID a_actorId, bool a_skipDialogue)
	{
		if (a_actorId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"EndInterruptPackage",
			[a_actorId, a_skipDialogue]() {
				if (auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
					actor && !actor->IsDeleted()) {
					actor->EndInterruptPackage(a_skipDialogue);
				}
			});
	}

	bool GameApi::StopAlarmOnActor(RE::FormID a_actorId)
	{
		if (a_actorId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"StopAlarmOnActor",
			[a_actorId]() {
				if (auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
					actor && !actor->IsDeleted()) {
					actor->StopAlarmOnActor();
				}
			});
	}

	bool GameApi::SetHeadtrackTarget(RE::FormID a_actorId, RE::FormID a_targetRefId, std::uint32_t a_type)
	{
		if (a_actorId == 0 || a_targetRefId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetHeadtrackTarget",
			[a_actorId, a_targetRefId, a_type]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* target = ObjectHandle::ResolveRefrByIdOnGameThread(a_targetRefId);
				if (!actor || !target || actor->IsDeleted() || target->IsDeleted()) return;
				if (auto* proc = actor->GetActorRuntimeData().currentProcess; proc && proc->high) {
					proc->high->SetHeadtrackTarget(ClampHeadTrackType(a_type), target);
				}
			});
	}

	bool GameApi::SetHeadtrackPosition(RE::FormID a_actorId, float a_x, float a_y, float a_z)
	{
		if (a_actorId == 0 || !std::isfinite(a_x) || !std::isfinite(a_y) || !std::isfinite(a_z)) {
			return false;
		}
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetHeadtrackPosition",
			[a_actorId, a_x, a_y, a_z]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				if (!actor || actor->IsDeleted()) return;
				// Headtrack state lives on HighProcessData; low/middle AI process crashes if null.
				if (auto* proc = actor->GetActorRuntimeData().currentProcess; proc && proc->high) {
					RE::NiPoint3 pos{ a_x, a_y, a_z };
					proc->SetHeadtrackTarget(actor, pos);
				}
			});
	}

	bool GameApi::ClearHeadtrackTarget(RE::FormID a_actorId, std::uint32_t a_type, bool a_defaultHold)
	{
		if (a_actorId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"ClearHeadtrackTarget",
			[a_actorId, a_type, a_defaultHold]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				if (!actor || actor->IsDeleted()) return;
				if (auto* proc = actor->GetActorRuntimeData().currentProcess; proc && proc->high) {
					proc->high->ClearHeadtrackTarget(ClampHeadTrackType(a_type), a_defaultHold);
				}
			});
	}

	bool GameApi::DrawWeapon(RE::FormID a_actorId, bool a_draw)
	{
		if (a_actorId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"DrawWeapon",
			[a_actorId, a_draw]() {
				if (auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
					actor && !actor->IsDeleted() && !actor->IsDead() && actor->Is3DLoaded()) {
					actor->DrawWeaponMagicHands(a_draw);
				}
			});
	}

	bool GameApi::SetDontMove(RE::FormID a_actorId, bool a_dontMove)
	{
		if (a_actorId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetDontMove",
			[a_actorId, a_dontMove]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				if (!actor || actor->IsDeleted()) return;
				auto& flags = actor->GetActorRuntimeData().boolFlags;
				if (a_dontMove) {
					flags.set(RE::Actor::BOOL_FLAGS::kMovementBlocked);
				} else {
					flags.reset(RE::Actor::BOOL_FLAGS::kMovementBlocked);
				}
				// Vanilla Papyrus Actor.SetDontMove sets lifeState to kRestrained + StopMoving(1.0f)
				// and restores kAlive on release (in addition to kMovementBlocked).
				if (!actor->IsPlayerRef() && !actor->IsDead()) {
					if (const auto* state = actor->AsActorState(); state) {
						const auto life = state->GetLifeState();
						if (a_dontMove && life == RE::ACTOR_LIFE_STATE::kAlive) {
							actor->SetLifeState(RE::ACTOR_LIFE_STATE::kRestrained);
							actor->StopMoving(1.0f);
						} else if (!a_dontMove && life == RE::ACTOR_LIFE_STATE::kRestrained) {
							actor->SetLifeState(RE::ACTOR_LIFE_STATE::kAlive);
						}
					}
				}
			});
	}

	bool GameApi::StopMoving(RE::FormID a_actorId, float a_delta)
	{
		if (a_actorId == 0 || !std::isfinite(a_delta)) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"StopMoving",
			[a_actorId, a_delta]() {
				if (auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
					actor && !actor->IsDeleted()) {
					actor->StopMoving(a_delta);
				}
			});
	}

	bool GameApi::EnableAI(RE::FormID a_actorId, bool a_enable)
	{
		if (a_actorId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"EnableAI",
			[a_actorId, a_enable]() {
				if (auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
					actor && !actor->IsDeleted()) {
					actor->EnableAI(a_enable);
				}
			});
	}

	bool GameApi::SetPlayerTeammate(RE::FormID a_actorId, bool a_teammate)
	{
		if (a_actorId == 0 || a_actorId == 0x14) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetPlayerTeammate",
			[a_actorId, a_teammate]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				if (!actor || actor->IsDeleted()) return;
				auto&      bits = actor->GetActorRuntimeData().boolBits;
				const bool wasTeammate = bits.all(RE::Actor::BOOL_BITS::kPlayerTeammate);
				if (a_teammate) {
					bits.set(RE::Actor::BOOL_BITS::kPlayerTeammate);
				} else {
					bits.reset(RE::Actor::BOOL_BITS::kPlayerTeammate);
				}
				// Keep PlayerCharacter::teammateCount in sync so follower-dependent checks/UI match vanilla.
				if (wasTeammate != a_teammate) {
					if (auto* pc = RE::PlayerCharacter::GetSingleton(); pc) {
						auto& count = pc->GetInfoRuntimeData().teammateCount;
						if (a_teammate) {
							++count;
						} else if (count > 0) {
							--count;
						}
					}
				}
			});
	}

	bool GameApi::SetActorBehaviorFlags(
		RE::FormID          a_actorId,
		std::optional<bool> a_noBleedoutRecovery,
		std::optional<bool> a_attackingDisabled,
		std::optional<bool> a_castingDisabled,
		std::optional<bool> a_allowPcDialogue)
	{
		if (a_actorId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetActorBehaviorFlags",
			[a_actorId, a_noBleedoutRecovery, a_attackingDisabled, a_castingDisabled, a_allowPcDialogue]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				if (!actor || actor->IsDeleted()) return;
				auto& flags = actor->GetActorRuntimeData().boolFlags;
				if (a_noBleedoutRecovery.has_value()) {
					if (*a_noBleedoutRecovery) flags.set(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery);
					else flags.reset(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery);
				}
				if (a_attackingDisabled.has_value()) {
					if (*a_attackingDisabled) flags.set(RE::Actor::BOOL_FLAGS::kAttackingDisabled);
					else flags.reset(RE::Actor::BOOL_FLAGS::kAttackingDisabled);
				}
				if (a_castingDisabled.has_value()) {
					if (*a_castingDisabled) flags.set(RE::Actor::BOOL_FLAGS::kCastingDisabled);
					else flags.reset(RE::Actor::BOOL_FLAGS::kCastingDisabled);
				}
				if (a_allowPcDialogue.has_value()) {
					actor->AllowPCDialogue(*a_allowPcDialogue);
				}
			});
	}

	bool GameApi::SetAlpha(RE::FormID a_actorId, float a_alpha)
	{
		if (a_actorId == 0 || !std::isfinite(a_alpha)) return false;
		const float clamped = std::clamp(a_alpha, 0.0f, 1.0f);
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetAlpha",
			[a_actorId, clamped]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				if (!actor || actor->IsDeleted()) return;
				// Vanilla Actor.SetAlpha writes scriptAlpha (clamped + 2.0f for instant no-fade) to
				// HighProcessData::unk2C8 and calls UpdateAlpha(), otherwise raw SetAlpha() is
				// overwritten on the next update.
				if (auto* proc = actor->GetActorRuntimeData().currentProcess; proc && proc->high) {
					*reinterpret_cast<float*>(&proc->high->unk2C8) = clamped + 2.0f;
					actor->UpdateAlpha();
				} else {
					actor->SetAlpha(clamped);
				}
			});
	}

	bool GameApi::SetExpression(RE::FormID a_actorId, std::uint32_t a_idx, float a_value)
	{
		if (a_actorId == 0 || !std::isfinite(a_value)) return false;
		const float clamped = std::clamp(a_value, 0.0f, 1.0f);
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetExpression",
			[a_actorId, a_idx, clamped]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				if (!actor || actor->IsDeleted() || !actor->Is3DLoaded()) return;
				if (auto* fg = actor->GetFaceGenAnimationData(); fg) {
					fg->SetExpressionOverride(a_idx, clamped);
				}
			});
	}

	bool GameApi::ClearExpressionOverride(RE::FormID a_actorId)
	{
		if (a_actorId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"ClearExpressionOverride",
			[a_actorId]() {
				if (auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
					actor && !actor->IsDeleted()) {
					actor->ClearExpressionOverride();
				}
			});
	}

	bool GameApi::PlayIdle(RE::FormID a_actorId, RE::FormID a_idleId, RE::FormID a_targetRefId)
	{
		if (a_actorId == 0 || a_idleId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"PlayIdle",
			[a_actorId, a_idleId, a_targetRefId]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* idle = RE::TESForm::LookupByID<RE::TESIdleForm>(a_idleId);
				auto* target = a_targetRefId != 0
					? ObjectHandle::ResolveRefrByIdOnGameThread(a_targetRefId)
					: actor;
				if (!actor || !idle || actor->IsDeleted() || actor->IsDead() || !actor->Is3DLoaded()) return;
				if (a_targetRefId != 0 && !target) return;
				if (auto* proc = actor->GetActorRuntimeData().currentProcess; proc) {
					proc->PlayIdle(actor, idle, target);
				}
			});
	}

	std::optional<bool> GameApi::PlayAnimation(
		RE::FormID a_actorId, std::string a_eventName, RE::FormID a_idleId, RE::FormID a_targetRefId)
	{
		if (a_actorId == 0 || (a_eventName.empty() && a_idleId == 0)) return std::nullopt;
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<bool>(
			"PlayAnimation",
			[a_actorId, name = std::move(a_eventName), a_idleId, a_targetRefId]() -> bool {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				if (!actor || actor->IsDeleted() || actor->IsDead() || !actor->Is3DLoaded()) return false;
				if (a_idleId == 0) return actor->NotifyAnimationGraph(RE::BSFixedString(name));

				auto* idle = RE::TESForm::LookupByID<RE::TESIdleForm>(a_idleId);
				auto* target = a_targetRefId != 0
					? ObjectHandle::ResolveRefrByIdOnGameThread(a_targetRefId)
					: actor;
				auto* proc = actor->GetActorRuntimeData().currentProcess;
				return idle && target && proc && proc->PlayIdle(actor, idle, target);
			});
	}

	bool GameApi::StopCurrentIdle(RE::FormID a_actorId, bool a_force)
	{
		if (a_actorId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"StopCurrentIdle",
			[a_actorId, a_force]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				if (!actor || actor->IsDeleted()) return;
				if (auto* proc = actor->GetActorRuntimeData().currentProcess; proc) {
					proc->StopCurrentIdle(actor, a_force);
				}
			});
	}

	bool GameApi::ClearFurniture(RE::FormID a_actorId)
	{
		if (a_actorId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"ClearFurniture",
			[a_actorId]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				if (!actor || actor->IsDeleted()) return;
				// Clearing the furniture of an actor who still sits leaves it "standing" in the sitting
				// pose, unable to walk or play animations: let the game stand it up instead.
				// (Kneeling idles count as sitting as well, but occupy nothing.)
				if (actor->AsActorState()->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal && actor->GetOccupiedFurniture()) {
					actor->InitiateGetUpPackage();
				} else if (auto* proc = actor->GetActorRuntimeData().currentProcess; proc) {
					proc->ClearFurniture(actor);
				}
			});
	}

	bool GameApi::InterruptCast(RE::FormID a_actorId, bool a_restoreMagicka)
	{
		if (a_actorId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"InterruptCast",
			[a_actorId, a_restoreMagicka]() {
				if (const auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
					actor && !actor->IsDeleted()) {
					actor->InterruptCast(a_restoreMagicka);
				}
			});
	}

	bool GameApi::KnockExplosion(RE::FormID a_actorId, float a_x, float a_y, float a_z, float a_magnitude)
	{
		if (a_actorId == 0 || !std::isfinite(a_x) || !std::isfinite(a_y) ||
			!std::isfinite(a_z) || !std::isfinite(a_magnitude)) {
			return false;
		}
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"KnockExplosion",
			[a_actorId, a_x, a_y, a_z, a_magnitude]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				if (!actor || actor->IsDeleted() || actor->IsDead() || !actor->Is3DLoaded()) return;
				if (auto* proc = actor->GetActorRuntimeData().currentProcess; proc) {
					const RE::NiPoint3 loc{ a_x, a_y, a_z };
					proc->KnockExplosion(actor, loc, a_magnitude);
				}
			});
	}

	bool GameApi::KnockParalyze(RE::FormID a_actorId)
	{
		if (a_actorId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"KnockParalyze",
			[a_actorId]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				if (!actor || actor->IsDeleted() || actor->IsDead() || !actor->Is3DLoaded()) return;
				if (auto* proc = actor->GetActorRuntimeData().currentProcess; proc) {
					proc->KnockParalyze(actor);
				}
			});
	}

	bool GameApi::CreateDetectionEvent(
		RE::FormID   a_actorId,
		float        a_x,
		float        a_y,
		float        a_z,
		std::int32_t a_soundLevel,
		RE::FormID   a_sourceRefId)
	{
		if (a_actorId == 0 || !std::isfinite(a_x) || !std::isfinite(a_y) || !std::isfinite(a_z)) {
			return false;
		}
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"CreateDetectionEvent",
			[a_actorId, a_x, a_y, a_z, a_soundLevel, a_sourceRefId]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* src = a_sourceRefId != 0
					? ObjectHandle::ResolveRefrByIdOnGameThread(a_sourceRefId)
					: actor;
				if (!actor || actor->IsDeleted() || (a_sourceRefId != 0 && !src)) return;
				if (auto* proc = actor->GetActorRuntimeData().currentProcess; proc) {
					const RE::NiPoint3 loc{ a_x, a_y, a_z };
					proc->SetActorsDetectionEvent(actor, loc, a_soundLevel, src);
				}
			});
	}

	bool GameApi::KillActor(RE::FormID a_actorId)
	{
		if (a_actorId == 0 || a_actorId == 0x14) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"KillActor",
			[a_actorId]() {
				if (auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
					actor && !actor->IsDeleted() && !actor->IsDead()) {
					// KillImmediate only flips the death state (body freezes standing); KillImpl is
					// Papyrus Actor.Kill(): death event, ragdoll, normal corpse.
					actor->KillImpl(nullptr, 0.0f, true, true);
				}
			});
	}

	bool GameApi::ResurrectActor(RE::FormID a_actorId, bool a_resetInventory, bool a_attach3d)
	{
		if (a_actorId == 0 || a_actorId == 0x14) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"ResurrectActor",
			[a_actorId, a_resetInventory, a_attach3d]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				// Vanilla Resurrect ignores living actors, editor StartsDead corpses (bit 9),
				// and passes attach3d only when 3D is currently loaded.
				if (actor && !actor->IsDeleted() && actor->IsDead() &&
					(actor->formFlags & RE::Actor::RecordFlags::kStartsDead) == 0) {
					actor->Resurrect(a_resetInventory, a_attach3d && (actor->Get3D() != nullptr));
				}
			});
	}

	namespace
	{
		struct BasePerk
		{
			RE::FormID  npc, perk;
			std::int8_t rank;   // it had before, 0 = none
		};
		std::vector<BasePerk> g_basePerks;  // game thread only

		// The perks of an NPC lie in its base, which every save of this game run shares.
		void RememberBasePerk(const RE::TESNPC* a_npc, RE::BGSPerk* a_perk)
		{
			const auto npc = a_npc->GetFormID(), perk = a_perk->GetFormID();
			if (std::ranges::any_of(g_basePerks, [&](const BasePerk& a) { return a.npc == npc && a.perk == perk; })) return;
			std::int8_t rank = 0;
			for (std::uint32_t i = 0; a_npc->perks && i < a_npc->perkCount; ++i) {
				if (a_npc->perks[i].perk == a_perk) rank = std::max<std::int8_t>(a_npc->perks[i].currentRank, 1);
			}
			g_basePerks.push_back({ npc, perk, rank });
		}
	}

	void GameApi::RestoreBasePerks()
	{
		for (const auto& was : g_basePerks) {
			auto* npc = RE::TESForm::LookupByID<RE::TESNPC>(was.npc);
			auto* perk = RE::TESForm::LookupByID<RE::BGSPerk>(was.perk);
			if (!npc || !perk) continue;
			if (was.rank > 0) npc->AddPerk(perk, was.rank);
			else npc->RemovePerk(perk);
		}
		g_basePerks.clear();
	}

	bool GameApi::AddPerk(RE::FormID a_actorId, RE::FormID a_perkId, std::uint32_t a_rank)
	{
		if (a_actorId == 0 || a_perkId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"AddPerk",
			[a_actorId, a_perkId, a_rank]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* perk = RE::TESForm::LookupByID<RE::BGSPerk>(a_perkId);
				if (!actor || !perk || actor->IsDeleted()) return;
				if (actor->IsPlayerRef()) {
					actor->AddPerk(perk, a_rank);
					return;
				}
				// Character::AddPerk is an empty no-op in Skyrim; follow po3_PapyrusExtender
				// by updating the NPC base perk array and applying perk entries manually.
				auto* npc = actor->GetActorBase();
				if (!npc) return;
				const auto rank = static_cast<std::int8_t>(std::clamp<std::uint32_t>(a_rank == 0 ? 1u : a_rank, 1u, 127u));
				RememberBasePerk(npc, perk);
				if (npc->AddPerk(perk, rank)) {
					for (const auto& entry : perk->perkEntries) {
						if (entry) {
							entry->ApplyPerkEntry(actor);
						}
					}
					actor->OnArmorActorValueChanged();
					if (auto* invChanges = actor->GetInventoryChanges(); invChanges) {
						invChanges->armorWeight = invChanges->totalWeight;
						invChanges->totalWeight = -1.0f;
						actor->GetActorRuntimeData().equippedWeight = -1.0f;
					}
				}
			});
	}

	bool GameApi::RemovePerk(RE::FormID a_actorId, RE::FormID a_perkId)
	{
		if (a_actorId == 0 || a_perkId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"RemovePerk",
			[a_actorId, a_perkId]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* perk = RE::TESForm::LookupByID<RE::BGSPerk>(a_perkId);
				if (!actor || !perk || actor->IsDeleted()) return;
				if (actor->IsPlayerRef()) {
					actor->RemovePerk(perk);
					return;
				}
				// Character::RemovePerk is an empty no-op in Skyrim; mirror AddPerk cleanup.
				auto* npc = actor->GetActorBase();
				if (!npc) return;
				RememberBasePerk(npc, perk);
				if (npc->RemovePerk(perk)) {
					for (const auto& entry : perk->perkEntries) {
						if (entry) {
							entry->RemovePerkEntry(actor);
						}
					}
					actor->OnArmorActorValueChanged();
					if (auto* invChanges = actor->GetInventoryChanges(); invChanges) {
						invChanges->armorWeight = invChanges->totalWeight;
						invChanges->totalWeight = -1.0f;
						actor->GetActorRuntimeData().equippedWeight = -1.0f;
					}
				}
			});
	}

	bool GameApi::AddShout(RE::FormID a_actorId, RE::FormID a_shoutId)
	{
		if (a_actorId == 0 || a_shoutId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"AddShout",
			[a_actorId, a_shoutId]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* shout = RE::TESForm::LookupByID<RE::TESShout>(a_shoutId);
				if (actor && shout && !actor->IsDeleted()) {
					actor->AddShout(shout);
				}
			});
	}

	bool GameApi::UnlockWord(RE::FormID a_actorId, RE::FormID a_wordId)
	{
		if (a_actorId == 0 || a_wordId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"UnlockWord",
			[a_actorId, a_wordId]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* word = RE::TESForm::LookupByID<RE::TESWordOfPower>(a_wordId);
				// Vanilla Game.UnlockWord only operates on the player and additionally marks the
				// word known and unlocks matching TESShout entries so the word is actually usable.
				if (!actor || !word || actor->IsDeleted() || !actor->IsPlayerRef()) return;
				actor->UnlockWord(word);
				word->SetPlayerKnows(true);
				if (auto* dh = RE::TESDataHandler::GetSingleton(); dh) {
					for (auto* shout : dh->GetFormArray<RE::TESShout>()) {
						if (!shout) continue;
						for (const auto& var : shout->variations) {
							if (var.word == word) {
								actor->AddShout(shout);
								break;
							}
						}
					}
				}
			});
	}

	bool GameApi::SetDefaultOutfit(RE::FormID a_actorId, RE::FormID a_outfitId, bool a_update3d)
	{
		if (a_actorId == 0 || a_actorId == 0x14 || a_outfitId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetDefaultOutfit",
			[a_actorId, a_outfitId, a_update3d]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* outfit = RE::TESForm::LookupByID<RE::BGSOutfit>(a_outfitId);
				if (actor && outfit && !actor->IsDeleted() && !actor->IsPlayerRef() && !actor->IsDead()) {
					actor->SetDefaultOutfit(outfit, a_update3d);
				}
			});
	}

	bool GameApi::ResetInventory(RE::FormID a_actorId, bool a_leveledOnly)
	{
		if (a_actorId == 0 || a_actorId == 0x14) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"ResetInventory",
			[a_actorId, a_leveledOnly]() {
				if (auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
					actor && !actor->IsDeleted() && !actor->IsPlayerRef()) {
					actor->ResetInventory(a_leveledOnly);
				}
			});
	}

	bool GameApi::EndDialogue(RE::FormID a_actorId)
	{
		if (a_actorId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"EndDialogue",
			[a_actorId]() {
				if (auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
					actor && !actor->IsDeleted()) {
					actor->EndDialogue();
				}
			});
	}

	// =========================================================================
	// Mutations: Crime, Factions & Quests
	// =========================================================================

	bool GameApi::ModCrimeGold(RE::FormID a_factionId, std::int32_t a_amount, bool a_violent)
	{
		if (a_factionId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"ModCrimeGold",
			[a_factionId, a_amount, a_violent]() {
				if (auto* fac = RE::TESForm::LookupByID<RE::TESFaction>(a_factionId); fac) {
					fac->ModCrimeGold(a_amount, a_violent);
				}
			});
	}

	bool GameApi::SetCrimeGold(RE::FormID a_factionId, std::int32_t a_gold, bool a_violent)
	{
		if (a_factionId == 0 || a_gold < 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetCrimeGold",
			[a_factionId, a_gold, a_violent]() {
				if (auto* fac = RE::TESForm::LookupByID<RE::TESFaction>(a_factionId); fac) {
					if (a_violent) {
						fac->SetCrimeGoldViolent(a_gold);
					} else {
						fac->SetCrimeGold(a_gold);
					}
				}
			});
	}

	bool GameApi::ClearAllCrimeGold(RE::FormID a_factionId)
	{
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"ClearAllCrimeGold",
			[a_factionId]() {
				auto* player = RE::PlayerCharacter::GetSingleton();
				if (!player) return;
				auto* fac = a_factionId != 0
					? RE::TESForm::LookupByID<RE::TESFaction>(a_factionId)
					: nullptr;
				player->ClearAllCrimeGold(fac);
			});
	}

	bool GameApi::PlayerPayCrimeGold(RE::FormID a_factionId, bool a_removeStolen, bool a_goToJail)
	{
		if (a_factionId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"PlayerPayCrimeGold",
			[a_factionId, a_removeStolen, a_goToJail]() {
				if (auto* fac = RE::TESForm::LookupByID<RE::TESFaction>(a_factionId); fac) {
					fac->PlayerPayCrimeGold(a_removeStolen, a_goToJail);
				}
			});
	}

	bool GameApi::SendPlayerToJail(RE::FormID a_factionId, bool a_removeInventory, bool a_realJail)
	{
		if (a_factionId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SendPlayerToJail",
			[a_factionId, a_removeInventory, a_realJail]() {
				if (auto* fac = RE::TESForm::LookupByID<RE::TESFaction>(a_factionId); fac) {
					fac->SendPlayerToJail(a_removeInventory, a_realJail);
				}
			});
	}

	bool GameApi::SetFactionAlly(RE::FormID a_factionAId, RE::FormID a_factionBId, bool a_selfFriend, bool a_otherFriend)
	{
		if (a_factionAId == 0 || a_factionBId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetFactionAlly",
			[a_factionAId, a_factionBId, a_selfFriend, a_otherFriend]() {
				auto* facA = RE::TESForm::LookupByID<RE::TESFaction>(a_factionAId);
				auto* facB = RE::TESForm::LookupByID<RE::TESFaction>(a_factionBId);
				if (facA && facB) {
					facA->SetAlly(facB, a_selfFriend, a_otherFriend);
				}
			});
	}

	bool GameApi::SetFactionEnemy(RE::FormID a_factionAId, RE::FormID a_factionBId, bool a_selfNeutral, bool a_otherNeutral)
	{
		if (a_factionAId == 0 || a_factionBId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetFactionEnemy",
			[a_factionAId, a_factionBId, a_selfNeutral, a_otherNeutral]() {
				auto* facA = RE::TESForm::LookupByID<RE::TESFaction>(a_factionAId);
				auto* facB = RE::TESForm::LookupByID<RE::TESFaction>(a_factionBId);
				if (facA && facB) {
					facA->SetEnemy(facB, a_selfNeutral, a_otherNeutral);
				}
			});
	}

	bool GameApi::StealAlarm(
		RE::FormID   a_thiefId,
		RE::FormID   a_refId,
		RE::FormID   a_itemId,
		std::int32_t a_num,
		std::int32_t a_total,
		RE::FormID   a_ownerId,
		bool         a_allowWarning)
	{
		if (a_thiefId == 0 || a_refId == 0 || a_itemId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"StealAlarm",
			[a_thiefId, a_refId, a_itemId, a_num, a_total, a_ownerId, a_allowWarning]() {
				auto* thief = ObjectHandle::ResolveActorByIdOnGameThread(a_thiefId);
				auto* thing = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
				auto* item = ObjectHandle::ResolveFormByIdOnGameThread(a_itemId);
				auto* owner = a_ownerId != 0 ? ObjectHandle::ResolveFormByIdOnGameThread(a_ownerId) : nullptr;
				if (thief && thing && item && !thief->IsDeleted()) {
					thief->StealAlarm(thing, item, a_num, a_total, owner, a_allowWarning);
				}
			});
	}

	bool GameApi::TrespassAlarm(
		RE::FormID   a_trespasserId,
		RE::FormID   a_refId,
		RE::FormID   a_ownershipId,
		std::int32_t a_crime)
	{
		if (a_trespasserId == 0 || a_refId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"TrespassAlarm",
			[a_trespasserId, a_refId, a_ownershipId, a_crime]() {
				auto* trespasser = ObjectHandle::ResolveActorByIdOnGameThread(a_trespasserId);
				auto* place = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
				auto* owner = a_ownershipId != 0 ? ObjectHandle::ResolveFormByIdOnGameThread(a_ownershipId) : nullptr;
				if (trespasser && place && !trespasser->IsDeleted()) {
					trespasser->TrespassAlarm(place, owner, a_crime);
				}
			});
	}

	bool GameApi::ClearQuestAlias(RE::FormID a_questId, std::uint32_t a_aliasId, std::string a_aliasName)
	{
		if (a_questId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"ClearQuestAlias",
			[a_questId, a_aliasId, aliasName = std::move(a_aliasName)]() {
				auto* quest = RE::TESForm::LookupByID<RE::TESQuest>(a_questId);
				const auto resolvedId = ResolveQuestAliasId(quest, a_aliasId, aliasName);
				if (!quest || !resolvedId.has_value()) return;

				RE::BGSBaseAlias* targetAlias = nullptr;
				{
					RE::BSReadLockGuard lk(quest->aliasAccessLock);
					for (auto* alias : quest->aliases) {
						if (alias && alias->aliasID == *resolvedId &&
							alias->GetVMTypeID() == RE::BGSRefAlias::VMTYPEID) {
							targetAlias = alias;
							break;
						}
					}
				}
				if (!targetAlias) return;

				auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
				auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
				if (!vm || !policy) return;

				const auto handle = policy->GetHandleForObject(RE::BGSRefAlias::VMTYPEID, targetAlias);
				if (handle != 0 && handle != policy->EmptyHandle()) {
					Papyrus::PapyrusBridge::DispatchMethodOnGameThreadHandle(handle, "ReferenceAlias", "Clear");
				}
			});
	}

	// =========================================================================
	// Mutations: References, FormLists, Audio & Player
	// =========================================================================

	bool GameApi::ActivateRef(RE::FormID a_refId, RE::FormID a_activatorId, bool a_defaultProcessingOnly)
	{
		if (a_refId == 0 || a_activatorId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"ActivateRef",
			[a_refId, a_activatorId, a_defaultProcessingOnly]() {
				auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
				auto* activator = ObjectHandle::ResolveRefrByIdOnGameThread(a_activatorId);
				if (refr && activator && !refr->IsDeleted() && !activator->IsDeleted()) {
					refr->ActivateRef(activator, 0, nullptr, 1, a_defaultProcessingOnly);
				}
			});
	}

	bool GameApi::SetLock(RE::FormID a_refId, bool a_locked, std::int32_t a_lockLevel)
	{
		if (a_refId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetLock",
			[a_refId, a_locked, a_lockLevel]() {
				auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
				if (!refr || refr->IsDeleted()) return;
				// Vanilla ObjectReference.Lock snaps open doors/containers shut before locking,
				// attaches ExtraLock when setting a level on an unlocked ref, and updates player crosshairs.
				if (a_locked) {
					RE::BGSOpenCloseForm::SetOpenState(refr, false, true);
				}
				auto* lock = refr->GetLock();
				if (!lock && (a_locked || (a_lockLevel >= 0 && a_lockLevel <= 255))) {
					lock = refr->AddLock();
				}
				if (lock) {
					if (a_lockLevel >= 0 && a_lockLevel <= 255) {
						lock->baseLevel = static_cast<std::int8_t>(a_lockLevel);
					}
					lock->SetLocked(a_locked);
					refr->AddLockChange();
					if (auto* pc = RE::PlayerCharacter::GetSingleton(); pc) {
						pc->UpdateCrosshairs();
					}
				}
			});
	}

	bool GameApi::SetRefOwner(RE::FormID a_refId, RE::FormID a_ownerFormId)
	{
		if (a_refId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetRefOwner",
			[a_refId, a_ownerFormId]() {
				auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
				auto* owner = a_ownerFormId != 0
					? ObjectHandle::ResolveFormByIdOnGameThread(a_ownerFormId)
					: nullptr;
				if (refr && !refr->IsDeleted()) {
					refr->SetOwner(owner);
				}
			});
	}

	bool GameApi::SetRefCollision(RE::FormID a_refId, bool a_enabled)
	{
		if (a_refId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetRefCollision",
			[a_refId, a_enabled]() {
				auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
				if (!refr || refr->IsDeleted()) return;
				// RecordFlags::kCollisionsDisabled alone does not update already-loaded 3D/Havok.
				refr->SetCollision(a_enabled);

				const auto gen = Core::SessionManager::GetSingleton()->Generation();
				if (g_savedCollisionGen != gen) {
					g_savedCollisionGen = gen;
					g_savedCollisionLayers.clear();
				}

				if (auto* actor = refr->As<RE::Actor>(); actor) {
					if (auto* ctrl = actor->GetCharController(); ctrl) {
						if (a_enabled) {
							ctrl->flags.reset(RE::CHARACTER_FLAGS::kNoCharacterCollisions);
						} else {
							ctrl->flags.set(RE::CHARACTER_FLAGS::kNoCharacterCollisions);
						}
					}
				} else if (auto* root = refr->Get3D(); root) {
					if (!a_enabled) {
						const auto cur = root->GetCollisionLayer();
						if (cur != RE::COL_LAYER::kNonCollidable && cur != RE::COL_LAYER::kUnidentified) {
							g_savedCollisionLayers[a_refId] = cur;
						}
						root->SetCollisionLayer(RE::COL_LAYER::kNonCollidable);
					} else if (const auto it = g_savedCollisionLayers.find(a_refId);
						it != g_savedCollisionLayers.end()) {
						root->SetCollisionLayer(it->second);
						g_savedCollisionLayers.erase(it);
					}
					// No cached layer (e.g. disabled in an earlier session): leave the 3D as is.
					// Guessing kStatic would break clutter/props; the original layer comes back
					// from the NIF when the 3D reloads.
				}
			});
	}

	bool GameApi::SetRefDisplayName(RE::FormID a_refId, std::string a_name, bool a_force)
	{
		if (a_refId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetRefDisplayName",
			[a_refId, name = std::move(a_name), a_force]() {
				if (auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
					refr && !refr->IsDeleted()) {
					refr->SetDisplayName(RE::BSFixedString(name), a_force);
				}
			});
	}

	bool GameApi::MoveToNearestNavmesh(RE::FormID a_refId, float a_minOffset)
	{
		if (a_refId == 0 || !std::isfinite(a_minOffset)) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"MoveToNearestNavmesh",
			[a_refId, a_minOffset]() {
				if (auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
					refr && !refr->IsDeleted()) {
					refr->MoveToNearestNavmesh(std::max(0.0f, a_minOffset));
				}
			});
	}

	bool GameApi::PlayRefAnimation(RE::FormID a_refId, std::string a_fromSeq, std::string a_toSeq)
	{
		if (a_refId == 0 || a_toSeq.empty()) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"PlayRefAnimation",
			[a_refId, fromSeq = std::move(a_fromSeq), toSeq = std::move(a_toSeq)]() {
				if (auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
					refr && !refr->IsDeleted()) {
					refr->PlayAnimation(fromSeq, toSeq);
				}
			});
	}

	bool GameApi::ApplyEffectShader(RE::FormID a_refId, RE::FormID a_shaderId, float a_duration)
	{
		if (a_refId == 0 || a_shaderId == 0 || !std::isfinite(a_duration)) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"ApplyEffectShader",
			[a_refId, a_shaderId, a_duration]() {
				auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
				auto* shader = RE::TESForm::LookupByID<RE::TESEffectShader>(a_shaderId);
				if (refr && shader && !refr->IsDeleted() && refr->Is3DLoaded()) {
					refr->ApplyEffectShader(shader, a_duration);
				}
			});
	}

	bool GameApi::ApplyArtObject(RE::FormID a_refId, RE::FormID a_artId, float a_duration)
	{
		if (a_refId == 0 || a_artId == 0 || !std::isfinite(a_duration)) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"ApplyArtObject",
			[a_refId, a_artId, a_duration]() {
				auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
				auto* art = RE::TESForm::LookupByID<RE::BGSArtObject>(a_artId);
				if (refr && art && !refr->IsDeleted() && refr->Is3DLoaded()) {
					refr->ApplyArtObject(art, a_duration);
				}
			});
	}

	bool GameApi::AddFormToList(RE::FormID a_listId, RE::FormID a_formId)
	{
		if (a_listId == 0 || a_formId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"AddFormToList",
			[a_listId, a_formId]() {
				auto* list = RE::TESForm::LookupByID<RE::BGSListForm>(a_listId);
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_formId);
				if (list && form && !list->HasForm(a_formId)) {
					list->AddForm(form);
				}
			});
	}

	bool GameApi::PlaySound(RE::FormID a_soundFormId, RE::FormID a_actorId)
	{
		if (a_soundFormId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"PlaySound",
			[a_soundFormId, a_actorId]() {
				if (a_actorId != 0) {
					if (auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
						actor && !actor->IsDeleted()) {
						RE::BSSoundHandle handle;
						actor->PlayASound(handle, a_soundFormId, false, 0);
					}
					return;
				}
				if (auto* audio = RE::BSAudioManager::GetSingleton(); audio) {
					// BSAudioManager::Play(FormID) only accepts BGSSoundDescriptorForm (SNDR); resolve
					// TESSound (SOUN) wrappers to their underlying descriptor so both work globally.
					auto*      form = ObjectHandle::ResolveFormByIdOnGameThread(a_soundFormId);
					auto*      snd = (form && !form->IsDeleted()) ? form->As<RE::TESSound>() : nullptr;
					RE::FormID playId = (snd && snd->descriptor) ? snd->descriptor->GetFormID() : a_soundFormId;
					audio->Play(playId);
				}
			});
	}

	bool GameApi::AddSkillExperience(std::string a_skillName, float a_amount)
	{
		const auto avOpt = ParseActorValueName(a_skillName);
		if (!avOpt || !std::isfinite(a_amount) || a_amount <= 0.0f) return false;
		const auto skill = *avOpt;
		// Reject non-skill actor values (e.g. Health) upfront instead of silently succeeding.
		if (skill < RE::ActorValue::kOneHanded || skill > RE::ActorValue::kEnchanting) {
			return false;
		}
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"AddSkillExperience",
			[skill, a_amount]() {
				if (auto* player = RE::PlayerCharacter::GetSingleton(); player) {
					player->AddSkillExperience(skill, a_amount);
				}
			});
	}

	bool GameApi::SetGodMode(bool a_enabled)
	{
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetGodMode",
			[a_enabled]() {
				if (auto* player = RE::PlayerCharacter::GetSingleton(); player) {
					player->SetGodMode(a_enabled);
				}
			});
	}

	bool GameApi::SetPlayerAiDriven(bool a_enabled)
	{
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetPlayerAiDriven",
			[a_enabled]() {
				if (auto* player = RE::PlayerCharacter::GetSingleton(); player) {
					player->SetAIDriven(a_enabled);
				}
			});
	}
}
