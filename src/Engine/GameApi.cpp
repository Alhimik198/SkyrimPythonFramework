#include "Core/StringUtils.h"
#include "Engine/GameApi.h"
#include "Engine/FormJournal.h"
#include "Engine/GameThreadDispatcher.h"
#include "Engine/NpcControl.h"
#include "Engine/ObjectHandle.h"

namespace SPF::Engine
{
	namespace
	{
		using Core::ToLowerAscii;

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

		std::string QuestObjectiveStateName(RE::QUEST_OBJECTIVE_STATE a_state)
		{
			switch (a_state) {
			case RE::QUEST_OBJECTIVE_STATE::kDormant: return "dormant";
			case RE::QUEST_OBJECTIVE_STATE::kDisplayed: return "displayed";
			case RE::QUEST_OBJECTIVE_STATE::kCompleted: return "completed";
			case RE::QUEST_OBJECTIVE_STATE::kCompletedDisplayed: return "completed_displayed";
			case RE::QUEST_OBJECTIVE_STATE::kFailed: return "failed";
			case RE::QUEST_OBJECTIVE_STATE::kFailedDisplayed: return "failed_displayed";
			default: return "unknown";
			}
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

		// Vanilla Papyrus AddItem/RemoveItem emit player HUD notices via sAddItemtoInventory /
		// sRemoveItemfromInventory when silent == false.
		void NotifyPlayerInventoryChange(
			RE::TESObjectREFR*  a_refr,
			RE::TESBoundObject* a_item,
			std::int32_t        a_count,
			bool                a_added,
			bool                a_silent)
		{
			if (a_silent || !a_refr || !a_refr->IsPlayerRef() || !a_item || a_count <= 0) {
				return;
			}
			const char* rawName = a_item->GetName();
			if (!rawName || !*rawName) {
				return;
			}
			const char* gmstKey = a_added ? "sAddItemtoInventory" : "sRemoveItemfromInventory";
			const char* verb = a_added ? "Added" : "Removed";
			if (auto* gmst = RE::GameSettingCollection::GetSingleton(); gmst) {
				if (const auto* setting = gmst->GetSetting(gmstKey); setting) {
					if (const char* s = setting->GetString(); s && *s) {
						verb = s;
					}
				}
			}
			const std::string msg = a_count > 1
				? std::format("{} ({}) {}", rawName, a_count, verb)
				: std::format("{} {}", rawName, verb);
			RE::SendHUDMessage::ShowHUDMessage(msg.c_str());
		}

		// Vanilla ObjectReference.AddItem validates IsInventoryObject(), expands FormLists recursively,
		// and rolls TESLevItem leveled lists via CalculateCurrentFormList instead of inserting raw LVLI forms.
		void AddBoundOrLeveledItem(
			RE::TESObjectREFR* a_refr,
			RE::TESForm*       a_form,
			std::int32_t       a_count,
			bool               a_silent,
			int                a_depth = 0)
		{
			if (!a_refr || !a_form || a_form->IsDeleted() || a_count <= 0 || a_depth > 4) {
				return;
			}
			if (auto* flist = a_form->As<RE::BGSListForm>(); flist) {
				flist->ForEachForm([&](RE::TESForm* a_entry) {
					if (a_entry) {
						AddBoundOrLeveledItem(a_refr, a_entry, a_count, a_silent, a_depth + 1);
					}
					return RE::BSContainer::ForEachResult::kContinue;
				});
				return;
			}
			if (auto* lvli = a_form->As<RE::TESLevItem>(); lvli) {
				std::uint16_t level = 1;
				if (auto* pc = RE::PlayerCharacter::GetSingleton(); pc) {
					level = pc->GetLevel();
				}
				const auto clampedCount = static_cast<std::int16_t>(std::clamp<std::int32_t>(a_count, 1, 32767));
				RE::BSScrapArray<RE::CALCED_OBJECT> calced;
				lvli->CalculateCurrentFormList(level, clampedCount, calced, 0, true);
				for (const auto& obj : calced) {
					auto* bound = obj.form ? obj.form->As<RE::TESBoundObject>() : nullptr;
					if (bound && !bound->IsDeleted() && bound->IsInventoryObject() && obj.count > 0) {
						const auto resolvedCount = static_cast<std::int32_t>(obj.count);
						a_refr->AddObjectToContainer(bound, nullptr, resolvedCount, nullptr);
						NotifyPlayerInventoryChange(a_refr, bound, resolvedCount, true, a_silent);
					}
				}
				return;
			}
			if (auto* bound = a_form->As<RE::TESBoundObject>(); bound && bound->IsInventoryObject()) {
				a_refr->AddObjectToContainer(bound, nullptr, a_count, nullptr);
				NotifyPlayerInventoryChange(a_refr, bound, a_count, true, a_silent);
			}
		}

		// Vanilla ObjectReference.RemoveItem validates IsInventoryObject(), expands FormLists,
		// and clamps against the current inventory count so HUD notifications never misreport 0-count removals.
		void RemoveBoundOrListItem(
			RE::TESObjectREFR* a_refr,
			RE::TESForm*       a_form,
			std::int32_t       a_count,
			bool               a_silent,
			int                a_depth = 0)
		{
			if (!a_refr || !a_form || a_form->IsDeleted() || a_count <= 0 || a_depth > 4) {
				return;
			}
			if (auto* flist = a_form->As<RE::BGSListForm>(); flist) {
				flist->ForEachForm([&](RE::TESForm* a_entry) {
					if (a_entry) {
						RemoveBoundOrListItem(a_refr, a_entry, a_count, a_silent, a_depth + 1);
					}
					return RE::BSContainer::ForEachResult::kContinue;
				});
				return;
			}
			auto* bound = a_form->As<RE::TESBoundObject>();
			if (!bound || !bound->IsInventoryObject()) {
				return;
			}
			auto counts = a_refr->GetInventoryCounts([bound](RE::TESBoundObject& a_obj) {
				return &a_obj == bound;
			});
			const std::int32_t have = counts.contains(bound) ? counts[bound] : 0;
			const std::int32_t toRemove = std::min(have, a_count);
			if (toRemove <= 0) {
				return;
			}
			a_refr->RemoveItem(bound, toRemove, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			NotifyPlayerInventoryChange(a_refr, bound, toRemove, false, a_silent);
		}

		// Vanilla Papyrus SetPosition/SetAngle/MoveTo require CanBeMoved() and reject dead Player.
		bool CanMoveReference(RE::TESObjectREFR* a_refr)
		{
			if (!a_refr || a_refr->IsDeleted() || !a_refr->CanBeMoved()) {
				return false;
			}
			if (a_refr->IsPlayerRef()) {
				if (const auto* pc = a_refr->As<RE::Actor>(); pc && pc->IsDead()) {
					return false;
				}
			}
			return true;
		}

		// Invokes TESObjectREFR::MoveTo_Impl (private in CommonLibSSE-NG TESObjectREFR.h; same SE+AE
		// relocation ID used in TESObjectREFR.cpp:1129) so 3D, Havok, heading, camera, and cell
		// transitions are updated atomically like vanilla Papyrus SetPosition/SetAngle/MoveTo.
		void MoveRefToImpl(
			RE::TESObjectREFR*         a_refr,
			const RE::ObjectRefHandle& a_targetHandle,
			RE::TESObjectCELL*         a_cell,
			RE::TESWorldSpace*         a_worldspace,
			const RE::NiPoint3&        a_pos,
			const RE::NiPoint3&        a_angle)
		{
			using func_t = void (*)(
				RE::TESObjectREFR*,
				const RE::ObjectRefHandle&,
				RE::TESObjectCELL*,
				RE::TESWorldSpace*,
				const RE::NiPoint3&,
				const RE::NiPoint3&);
			static REL::Relocation<func_t> func{ RELOCATION_ID(56227, 56626) };
			func(a_refr, a_targetHandle, a_cell, a_worldspace, a_pos, a_angle);
		}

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

	namespace
	{
		std::atomic<std::shared_ptr<const std::unordered_map<std::string, RE::ActorValue>>> g_avNameCache;
	}

	void GameApi::BuildActorValueNameCache()
	{
		auto map = std::make_shared<std::unordered_map<std::string, RE::ActorValue>>();
		if (auto* list = RE::ActorValueList::GetSingleton(); list) {
			for (std::int32_t i = 0; i < std::to_underlying(RE::ActorValue::kTotal); ++i) {
				const auto* info = list->actorValues[i];
				if (info && info->enumName && *info->enumName) {
					map->emplace(ToLowerAscii(info->enumName), static_cast<RE::ActorValue>(i));
				}
			}
		}
		g_avNameCache.store(std::move(map));
	}

	std::optional<RE::ActorValue> GameApi::ParseActorValueName(std::string_view a_name)
	{
		const auto trimmed = Core::TrimAscii(a_name);
		if (trimmed.empty()) {
			return std::nullopt;
		}

		static const std::unordered_map<std::string, RE::ActorValue> kAliases = {
			{ "armor", RE::ActorValue::kDamageResist },
			{ "fireresist", RE::ActorValue::kResistFire },
			{ "frostresist", RE::ActorValue::kResistFrost },
			{ "shockresist", RE::ActorValue::kResistShock },
			{ "magicresist", RE::ActorValue::kResistMagic },
			{ "archery", RE::ActorValue::kArchery },
			{ "marksman", RE::ActorValue::kArchery },
			{ "speech", RE::ActorValue::kSpeech },
			{ "speechcraft", RE::ActorValue::kSpeech }
		};

		const auto lower = ToLowerAscii(trimmed);
		if (const auto ait = kAliases.find(lower); ait != kAliases.end()) {
			return ait->second;
		}

		if (const auto cache = g_avNameCache.load(); cache) {
			if (const auto it = cache->find(lower); it != cache->end()) {
				return it->second;
			}
		}

		static const std::unordered_map<std::string, RE::ActorValue> kFallbackMap = {
			{ "health", RE::ActorValue::kHealth },
			{ "magicka", RE::ActorValue::kMagicka },
			{ "stamina", RE::ActorValue::kStamina },
			{ "healrate", RE::ActorValue::kHealRate },
			{ "magickarate", RE::ActorValue::kMagickaRate },
			{ "staminarate", RE::ActorValue::kStaminaRate },
			{ "speedmult", RE::ActorValue::kSpeedMult },
			{ "carryweight", RE::ActorValue::kCarryWeight },
			{ "inventoryweight", RE::ActorValue::kInventoryWeight },
			{ "damageresist", RE::ActorValue::kDamageResist },
			{ "poisonresist", RE::ActorValue::kPoisonResist },
			{ "resistfire", RE::ActorValue::kResistFire },
			{ "resistfrost", RE::ActorValue::kResistFrost },
			{ "resistshock", RE::ActorValue::kResistShock },
			{ "resistmagic", RE::ActorValue::kResistMagic },
			{ "attackdamagemult", RE::ActorValue::kAttackDamageMult },
			{ "weaponspeedmult", RE::ActorValue::kWeaponSpeedMult },
			{ "shoutrecoverymult", RE::ActorValue::kShoutRecoveryMult },
			{ "onehanded", RE::ActorValue::kOneHanded },
			{ "twohanded", RE::ActorValue::kTwoHanded },
			{ "block", RE::ActorValue::kBlock },
			{ "smithing", RE::ActorValue::kSmithing },
			{ "heavyarmor", RE::ActorValue::kHeavyArmor },
			{ "lightarmor", RE::ActorValue::kLightArmor },
			{ "pickpocket", RE::ActorValue::kPickpocket },
			{ "lockpicking", RE::ActorValue::kLockpicking },
			{ "sneak", RE::ActorValue::kSneak },
			{ "alchemy", RE::ActorValue::kAlchemy },
			{ "alteration", RE::ActorValue::kAlteration },
			{ "conjuration", RE::ActorValue::kConjuration },
			{ "destruction", RE::ActorValue::kDestruction },
			{ "illusion", RE::ActorValue::kIllusion },
			{ "restoration", RE::ActorValue::kRestoration },
			{ "enchanting", RE::ActorValue::kEnchanting },
			{ "staminaratemult", RE::ActorValue::kStaminaRateMult },
			{ "healratemult", RE::ActorValue::kHealRateMult },
			{ "magickaratemult", RE::ActorValue::kMagickaRateMult },
			{ "aggression", RE::ActorValue::kAggression },
			{ "confidence", RE::ActorValue::kConfidence },
			{ "morality", RE::ActorValue::kMorality },
			{ "mood", RE::ActorValue::kMood },
			{ "assistance", RE::ActorValue::kAssistance },
			{ "meleedamage", RE::ActorValue::kMeleeDamage },
			{ "unarmeddamage", RE::ActorValue::kUnarmedDamage },
			{ "mass", RE::ActorValue::kMass },
			{ "voicepoints", RE::ActorValue::kVoicePoints },
			{ "voicerate", RE::ActorValue::kVoiceRate }
		};

		const auto it = kFallbackMap.find(lower);
		if (it == kFallbackMap.end()) return std::nullopt;
		return it->second;
	}

	FormSnapshot GameApi::BuildFormSnapshot(const RE::TESForm* a_form)
	{
		FormSnapshot snap;
		if (!a_form) return snap;
		const auto id = ObjectHandle::DescribeFormOnGameThread(a_form);
		snap.valid = true;
		snap.formId = id.formId;
		snap.localFormId = id.localFormId;
		snap.pluginName = id.pluginName;
		snap.stableKey = ObjectHandle::MakeStableFormKey(a_form);
		snap.formType = id.formType;
		snap.editorId = id.editorId;
		snap.name = id.name;
		return snap;
	}

	std::optional<std::uint32_t> GameApi::ResolveQuestAliasId(
		const RE::TESQuest* a_quest,
		std::uint32_t       a_aliasId,
		std::string_view    a_aliasName)
	{
		if (!a_quest) {
			return std::nullopt;
		}
		const auto trimmed = Core::TrimAscii(a_aliasName);
		if (trimmed.empty()) {
			return a_aliasId;
		}
		const auto          wantedLower = ToLowerAscii(trimmed);
		RE::BSReadLockGuard lk(a_quest->aliasAccessLock);
		for (const auto* alias : a_quest->aliases) {
			if (!alias) continue;
			const char* nm = alias->aliasName.c_str();
			if (nm && ToLowerAscii(nm) == wantedLower) {
				return alias->aliasID;
			}
		}
		return std::nullopt;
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
					out.factions.push_back(FactionRankSnapshot{ id.formId, id.editorId, id.name, a_rank });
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

	namespace
	{
		RE::BGSKeyword* ResolveKeywordSpec(std::string_view a_spec)
		{
			const auto trimmed = Core::TrimAscii(a_spec);
			if (trimmed.empty()) return nullptr;
			const std::string specStr(trimmed);
			if (auto* kw = RE::TESForm::LookupByEditorID<RE::BGSKeyword>(specStr); kw) {
				return kw;
			}
			std::string_view hexSv = trimmed;
			int              base = 10;
			if (hexSv.starts_with("0x") || hexSv.starts_with("0X")) {
				hexSv.remove_prefix(2);
				base = 16;
			}
			RE::FormID id = 0;
			const auto [ptr, ec] = std::from_chars(hexSv.data(), hexSv.data() + hexSv.size(), id, base);
			if (ec == std::errc{} && ptr == hexSv.data() + hexSv.size() && id != 0) {
				return RE::TESForm::LookupByID<RE::BGSKeyword>(id);
			}
			return nullptr;
		}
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

	std::optional<std::vector<NearbyRefSnapshot>> GameApi::GetReferencesInRange(
		RE::FormID  a_originId,
		float       a_radius,
		std::size_t a_maxResults,
		bool        a_actorsOnly,
		std::vector<std::uint8_t> a_baseFormTypes,
		bool        a_includeDisabled)
	{
		const float       radius = std::clamp(std::isfinite(a_radius) ? a_radius : 1024.0f, 1.0f, 16384.0f);
		const std::size_t maxResults = std::clamp<std::size_t>(a_maxResults, 1, 256);

		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<std::vector<NearbyRefSnapshot>>(
			"GetReferencesInRange",
			[a_originId, radius, maxResults, a_actorsOnly, a_includeDisabled, types = std::move(a_baseFormTypes)]() -> std::vector<NearbyRefSnapshot> {
				std::vector<NearbyRefSnapshot> out;
				auto* tes = RE::TES::GetSingleton();
				auto* origin = ObjectHandle::ResolveRefrByIdOnGameThread(a_originId);
				if (!tes || !origin) return out;

				const auto originPos = origin->GetPosition();
				std::vector<std::pair<float, RE::TESObjectREFR*>> hits;
				tes->ForEachReferenceInRange(origin, radius, [&](RE::TESObjectREFR* a_ref) {
					if (!a_ref || a_ref == origin || a_ref->IsDeleted()) {
						return RE::BSContainer::ForEachResult::kContinue;
					}
					if (!a_includeDisabled && a_ref->IsDisabled()) {  // not in the world, e.g. quest NPCs before their quest
						return RE::BSContainer::ForEachResult::kContinue;
					}
					const auto* actor = a_ref->As<RE::Actor>();
					if (a_actorsOnly && !actor) {
						return RE::BSContainer::ForEachResult::kContinue;
					}
					if (!types.empty()) {  // filter before the 256 cap: towns have thousands of refs
						const auto* base = a_ref->GetBaseObject();
						if (!base || std::ranges::find(types, static_cast<std::uint8_t>(base->GetFormType())) == types.end()) {
							return RE::BSContainer::ForEachResult::kContinue;
						}
					}

					const auto pos = a_ref->GetPosition();
					const float dist = originPos.GetDistance(pos);
					if (dist > radius) {
						return RE::BSContainer::ForEachResult::kContinue;
					}

					// No early stop: the engine visits refs in arbitrary order, so stopping after N hits
					// could drop the nearest ones. Collect cheap (distance, ref) pairs, build snapshots
					// only for the nearest maxResults below.
					hits.emplace_back(dist, a_ref);
					return RE::BSContainer::ForEachResult::kContinue;
				});

				const auto byDist = [](const auto& a, const auto& b) { return a.first < b.first; };
				const std::size_t keep = std::min(hits.size(), maxResults);
				std::partial_sort(hits.begin(), hits.begin() + keep, hits.end(), byDist);
				out.reserve(keep);
				for (std::size_t i = 0; i < keep; ++i) {
					out.push_back(BuildNearbyRefSnapshot(hits[i].second, hits[i].first));
				}
				return out;
			});
	}

	std::optional<std::vector<ProjectileSnapshot>> GameApi::GetProjectiles(RE::FormID a_shooterId, std::uint32_t a_maxResults)
	{
		const std::uint32_t maxResults = std::clamp<std::uint32_t>(a_maxResults, 1, 128);
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<std::vector<ProjectileSnapshot>>(
			"GetProjectiles",
			[a_shooterId, maxResults]() -> std::vector<ProjectileSnapshot> {
				std::vector<ProjectileSnapshot> out;
				auto* mgr = RE::Projectile::Manager::GetSingleton();
				if (!mgr) {
					return out;
				}
				RE::BSSpinLockGuard lk(mgr->projectileLock);
				auto visit = [&](const RE::BSTArray<RE::ProjectileHandle>& a_list) {
					for (const auto& handle : a_list) {
						if (out.size() >= maxResults) {
							return;
						}
						const auto proj = handle.get();
						if (!proj || proj->IsDeleted()) {
							continue;
						}
						auto& rt = proj->GetProjectileRuntimeData();
						const auto shooter = rt.shooter.get();
						const RE::FormID shooterId = shooter ? shooter->GetFormID() : 0;
						if (a_shooterId != 0 && shooterId != a_shooterId) {
							continue;
						}
						ProjectileSnapshot s;
						s.refId = proj->GetFormID();
						if (const auto* base = proj->GetBaseObject()) {
							s.baseId = base->GetFormID();
						}
						s.shooterId = shooterId;
						switch (proj->GetFormType()) {
						case RE::FormType::ProjectileMissile: s.kind = "missile"; break;
						case RE::FormType::ProjectileArrow: s.kind = "arrow"; break;
						case RE::FormType::ProjectileGrenade: s.kind = "grenade"; break;
						case RE::FormType::ProjectileBeam: s.kind = "beam"; break;
						case RE::FormType::ProjectileFlame: s.kind = "flame"; break;
						case RE::FormType::ProjectileCone: s.kind = "cone"; break;
						case RE::FormType::ProjectileBarrier: s.kind = "barrier"; break;
						default: s.kind = "other"; break;
						}
						const auto p = proj->GetPosition();
						s.pos[0] = p.x;
						s.pos[1] = p.y;
						s.pos[2] = p.z;
						s.velocity[0] = rt.linearVelocity.x;
						s.velocity[1] = rt.linearVelocity.y;
						s.velocity[2] = rt.linearVelocity.z;
						s.livingTime = rt.livingTime;
						s.distanceMoved = rt.distanceMoved;
						for (const auto* impact : rt.impacts) {
							if (!impact) {
								continue;
							}
							s.hasImpact = true;
							s.impactPos[0] = impact->desiredTargetLoc.x;
							s.impactPos[1] = impact->desiredTargetLoc.y;
							s.impactPos[2] = impact->desiredTargetLoc.z;
							if (const auto hit = impact->collidee.get()) {
								s.impactRefId = hit->GetFormID();
							}
							break;
						}
						out.push_back(std::move(s));
					}
				};
				visit(mgr->unlimited);
				visit(mgr->limited);
				visit(mgr->pending);
				return out;
			});
	}

	std::optional<CameraSnapshot> GameApi::GetCamera()
	{
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<CameraSnapshot>(
			"GetCamera",
			[]() -> CameraSnapshot {
				CameraSnapshot out;
				auto* cam = RE::PlayerCamera::GetSingleton();
				if (!cam || !cam->cameraRoot) {
					return out;
				}
				const auto& w = cam->cameraRoot->world;
				out.pos[0] = w.translate.x;
				out.pos[1] = w.translate.y;
				out.pos[2] = w.translate.z;
				// The camera looks along the local +Y axis: column 1 of the world rotation.
				out.forward[0] = w.rotate.entry[0][1];
				out.forward[1] = w.rotate.entry[1][1];
				out.forward[2] = w.rotate.entry[2][1];
				out.firstPerson = cam->IsInFirstPerson();
				out.valid = true;
				return out;
			});
	}

	std::optional<NearbyRefSnapshot> GameApi::GetCrosshairRef()
	{
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<NearbyRefSnapshot>(
			"GetCrosshairRef",
			[]() -> NearbyRefSnapshot {
				auto* pick = RE::CrosshairPickData::GetSingleton();
				if (!pick) {
					return NearbyRefSnapshot{};
				}

				auto refPtr = pick->GetActiveTarget().get();
#if defined(EXCLUSIVE_SKYRIM_FLAT)
				if (!refPtr) {
					refPtr = pick->targetActor.get();
				}
#endif
				if (!refPtr || refPtr->IsDeleted()) {
					return NearbyRefSnapshot{};
				}

				float dist = 0.0f;
				if (const auto* player = RE::PlayerCharacter::GetSingleton(); player) {
					dist = player->GetPosition().GetDistance(refPtr->GetPosition());
				}
				return BuildNearbyRefSnapshot(refPtr.get(), dist);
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

	std::optional<FormSnapshot> GameApi::LookupForm(RE::FormID a_formId)
	{
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<FormSnapshot>(
			"LookupForm",
			[a_formId]() -> FormSnapshot {
				return BuildFormSnapshot(ObjectHandle::ResolveFormByIdOnGameThread(a_formId));
			});
	}

	std::optional<FormSnapshot> GameApi::LookupFormByEditorId(std::string_view a_editorId)
	{
		std::string edid(a_editorId);
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<FormSnapshot>(
			"LookupFormByEditorId",
			[edid = std::move(edid)]() -> FormSnapshot {
				return BuildFormSnapshot(RE::TESForm::LookupByEditorID(edid));
			});
	}

	std::optional<FormSnapshot> GameApi::LookupFormByModAndId(std::string_view a_plugin, std::uint32_t a_localId)
	{
		std::string plugin(a_plugin);
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<FormSnapshot>(
			"LookupFormByModAndId",
			[plugin = std::move(plugin), a_localId]() -> FormSnapshot {
				auto* dh = RE::TESDataHandler::GetSingleton();
				if (!dh) return FormSnapshot{};
				return BuildFormSnapshot(dh->LookupForm(a_localId, plugin));
			});
	}

	std::optional<FormSnapshot> GameApi::LookupFormByStableKey(std::string_view a_stableKey)
	{
		std::string key(a_stableKey);
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<FormSnapshot>(
			"LookupFormByStableKey",
			[key = std::move(key)]() -> FormSnapshot {
				return BuildFormSnapshot(ObjectHandle::ResolveStableFormKeyOnGameThread(key));
			});
	}

	std::optional<WorldSnapshot> GameApi::GetWorldSnapshot()
	{
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<WorldSnapshot>(
			"GetWorldSnapshot",
			[]() -> WorldSnapshot {
				WorldSnapshot out;
				out.valid = true;
				if (auto* cal = RE::Calendar::GetSingleton(); cal) {
					out.gameHour = cal->GetHour();
					out.daysPassed = cal->GetDaysPassed();
					out.timeScale = cal->GetTimescale();
				}
				if (auto* sky = RE::Sky::GetSingleton(); sky && sky->currentWeather) {
					out.weatherFormId = sky->currentWeather->GetFormID();
					if (const char* ed = sky->currentWeather->GetFormEditorID(); ed) {
						out.weatherEditorId = ed;
					}
				}
				if (auto* player = RE::PlayerCharacter::GetSingleton(); player) {
					if (auto* cell = player->GetParentCell(); cell) {
						out.cellFormId = cell->GetFormID();
						if (const char* cn = cell->GetName(); cn) out.cellName = cn;
						out.isInterior = cell->IsInteriorCell();
					}
					if (auto* ws = player->GetWorldspace(); ws) {
						out.worldspaceFormId = ws->GetFormID();
						if (const char* wn = ws->GetName(); wn) out.worldspaceName = wn;
					}
					if (const auto* loc = player->GetCurrentLocation(); loc) {
						out.locationFormId = loc->GetFormID();
						if (const char* nm = loc->GetFullName(); nm) out.locationName = nm;
					}
				}
				return out;
			});
	}

	std::optional<std::vector<InventoryItemSnapshot>> GameApi::GetInventory(RE::FormID a_formId, std::size_t a_limit)
	{
		const std::size_t clampedLimit = std::clamp<std::size_t>(a_limit, 1, 1024);
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<std::vector<InventoryItemSnapshot>>(
			"GetInventory",
			[a_formId, clampedLimit]() -> std::vector<InventoryItemSnapshot> {
				std::vector<InventoryItemSnapshot> out;
				auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_formId);
				if (!refr) return out;

				const auto inv = refr->GetInventory();
				out.reserve(std::min(inv.size(), clampedLimit));
				for (const auto& [obj, data] : inv) {
					if (!obj || data.first <= 0) continue;
					InventoryItemSnapshot item;
					const auto            id = ObjectHandle::DescribeFormOnGameThread(obj);
					item.formId = id.formId;
					item.stableKey = ObjectHandle::MakeStableFormKey(obj);
					item.editorId = id.editorId;
					item.name = (data.second && data.second->GetDisplayName()) ? data.second->GetDisplayName() : id.name;
					item.formType = id.formType;
					item.count = data.first;
					item.worn = data.second ? data.second->IsWorn() : false;
					out.push_back(std::move(item));
					if (out.size() >= clampedLimit) break;
				}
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

	bool GameApi::ShowNotification(std::string a_text)
	{
		if (a_text.empty()) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"ShowNotification",
			[text = std::move(a_text)]() {
				RE::SendHUDMessage::ShowHUDMessage(text.c_str());
			});
	}

	bool GameApi::PrintConsole(std::string a_text)
	{
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"PrintConsole",
			[text = std::move(a_text)]() {
				if (auto* console = RE::ConsoleLog::GetSingleton(); console) {
					console->Print("%s", text.c_str());
				}
			},
			false);
	}

	bool GameApi::AddItem(RE::FormID a_actorId, RE::FormID a_itemId, std::int32_t a_count, bool a_silent)
	{
		if (a_count <= 0 || a_itemId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"AddItem",
			[a_actorId, a_itemId, a_count, a_silent]() {
				auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_actorId);
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_itemId);
				if (refr && form) {
					AddBoundOrLeveledItem(refr, form, a_count, a_silent);
				}
			});
	}

	bool GameApi::RemoveItem(RE::FormID a_actorId, RE::FormID a_itemId, std::int32_t a_count, bool a_silent)
	{
		if (a_count <= 0 || a_itemId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"RemoveItem",
			[a_actorId, a_itemId, a_count, a_silent]() {
				auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_actorId);
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_itemId);
				if (refr && form) {
					RemoveBoundOrListItem(refr, form, a_count, a_silent);
				}
			});
	}

	bool GameApi::AddSpell(RE::FormID a_actorId, RE::FormID a_spellId)
	{
		if (a_actorId == 0 || a_spellId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"AddSpell",
			[a_actorId, a_spellId]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_spellId);
				auto* spell = form ? form->As<RE::SpellItem>() : nullptr;
				if (actor && spell) {
					actor->AddSpell(spell);
				}
			});
	}

	bool GameApi::RemoveSpell(RE::FormID a_actorId, RE::FormID a_spellId)
	{
		if (a_actorId == 0 || a_spellId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"RemoveSpell",
			[a_actorId, a_spellId]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_spellId);
				auto* spell = form ? form->As<RE::SpellItem>() : nullptr;
				if (actor && spell) {
					actor->RemoveSpell(spell);
				}
			});
	}

	bool GameApi::CastSpell(
		RE::FormID a_casterId,
		RE::FormID a_spellId,
		RE::FormID a_targetId,
		float      a_effectiveness,
		float      a_magnitudeOverride)
	{
		if (a_casterId == 0 || a_spellId == 0) return false;
		if (!std::isfinite(a_effectiveness)) a_effectiveness = 1.0f;
		if (!std::isfinite(a_magnitudeOverride)) a_magnitudeOverride = 0.0f;

		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"CastSpell",
			[a_casterId, a_spellId, a_targetId, a_effectiveness, a_magnitudeOverride]() {
				auto* caster = ObjectHandle::ResolveActorByIdOnGameThread(a_casterId);
				auto* spellForm = ObjectHandle::ResolveFormByIdOnGameThread(a_spellId);
				auto* magicItem = spellForm ? spellForm->As<RE::MagicItem>() : nullptr;
				auto* targetRef = a_targetId != 0
					? ObjectHandle::ResolveRefrByIdOnGameThread(a_targetId)
					: static_cast<RE::TESObjectREFR*>(caster);
				// Vanilla Spell.Cast refuses unresolved explicit targets, permanent spells
				// (abilities/diseases/addictions), and unloaded/detached cells.
				if (!caster || !magicItem || magicItem->IsPermanent()) return;
				if (a_targetId != 0 && !targetRef) return;
				auto* cell = caster->GetParentCell();
				if (!cell || !cell->IsAttached()) return;

				if (auto* mc = caster->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant); mc) {
					mc->InterruptCast(false);
					mc->CastSpellImmediate(
						magicItem,
						false,
						targetRef,
						a_effectiveness,
						false,
						a_magnitudeOverride,
						caster);
				}
			});
	}

	bool GameApi::DispelSpell(RE::FormID a_actorId, RE::FormID a_spellId, RE::FormID a_casterId)
	{
		if (a_actorId == 0 || a_spellId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"DispelSpell",
			[a_actorId, a_spellId, a_casterId]() {
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* spellForm = ObjectHandle::ResolveFormByIdOnGameThread(a_spellId);
				auto* magicItem = spellForm ? spellForm->As<RE::MagicItem>() : nullptr;
				auto* caster = a_casterId != 0 ? ObjectHandle::ResolveActorByIdOnGameThread(a_casterId) : nullptr;
				// In MagicTarget::DispelEffect, an empty casterHandle acts as a wildcard matching
				// all casters; abort if an explicit a_casterId failed to resolve.
				if (!actor || !magicItem || (a_casterId != 0 && !caster)) return;

				if (auto* mt = actor->AsMagicTarget(); mt) {
					auto casterHandle = caster ? caster->GetHandle() : RE::ActorHandle{};
					mt->DispelEffect(magicItem, casterHandle, nullptr);
				}
			});
	}

	bool GameApi::EquipItem(
		RE::FormID    a_actorId,
		RE::FormID    a_itemId,
		std::uint32_t a_count,
		bool          a_force,
		bool          a_silent)
	{
		if (a_actorId == 0 || a_itemId == 0 || a_count == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"EquipItem",
			[a_actorId, a_itemId, a_count, a_force, a_silent]() {
				auto* eq = RE::ActorEquipManager::GetSingleton();
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_itemId);
				auto* bound = form ? form->As<RE::TESBoundObject>() : nullptr;
				if (!eq || !actor || !bound || actor->IsDead() || !bound->IsInventoryObject()) {
					return;
				}
				// Vanilla Papyrus Actor.EquipItem auto-adds missing items and equips the full
				// stack of Ammo when a_count == 1.
				auto counts = actor->GetInventoryCounts([bound](RE::TESBoundObject& a_obj) {
					return &a_obj == bound;
				});
				std::int32_t have = counts.contains(bound) ? counts[bound] : 0;
				const auto   addCount = static_cast<std::int32_t>(
                    std::min<std::uint32_t>(a_count, static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())));
				if (have <= 0 && addCount > 0) {
					actor->AddObjectToContainer(bound, nullptr, addCount, nullptr);
					have = addCount;
				}
				std::uint32_t equipCount = a_count;
				if (bound->Is(RE::FormType::Ammo) && a_count == 1 && have > 1) {
					equipCount = static_cast<std::uint32_t>(have);
				}
				eq->EquipObject(actor, bound, nullptr, equipCount, nullptr, true, a_force, !a_silent, false);
			});
	}

	bool GameApi::UnequipItem(
		RE::FormID    a_actorId,
		RE::FormID    a_itemId,
		std::uint32_t a_count,
		bool          a_force,
		bool          a_silent)
	{
		if (a_actorId == 0 || a_itemId == 0 || a_count == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"UnequipItem",
			[a_actorId, a_itemId, a_count, a_force, a_silent]() {
				auto* eq = RE::ActorEquipManager::GetSingleton();
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_itemId);
				auto* bound = form ? form->As<RE::TESBoundObject>() : nullptr;
				if (!eq || !actor || !bound || actor->IsDead() || !bound->IsInventoryObject()) {
					return;
				}
				// Vanilla Papyrus Actor.UnequipItem strips ExtraCannotWear so force-equipped items
				// can be unequipped cleanly.
				auto inv = actor->GetInventory([bound](RE::TESBoundObject& a_obj) {
					return &a_obj == bound;
				});
				if (auto it = inv.find(bound); it != inv.end() && it->second.second && it->second.second->extraLists) {
					for (auto* xList : *it->second.second->extraLists) {
						if (xList) {
							xList->RemoveByType(RE::ExtraDataType::kCannotWear);
						}
					}
				}
				eq->UnequipObject(actor, bound, nullptr, a_count, nullptr, true, a_force, !a_silent, false, nullptr);
			});
	}

	bool GameApi::EquipSpell(RE::FormID a_actorId, RE::FormID a_spellId, RE::FormID a_equipSlotId)
	{
		if (a_actorId == 0 || a_spellId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"EquipSpell",
			[a_actorId, a_spellId, a_equipSlotId]() {
				auto* eq = RE::ActorEquipManager::GetSingleton();
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_spellId);
				auto* spell = form ? form->As<RE::SpellItem>() : nullptr;
				const RE::BGSEquipSlot* slot = nullptr;
				if (a_equipSlotId != 0) {
					if (auto* slotForm = ObjectHandle::ResolveFormByIdOnGameThread(a_equipSlotId); slotForm) {
						slot = slotForm->As<RE::BGSEquipSlot>();
					}
				}
				if (eq && actor && spell) {
					eq->EquipSpell(actor, spell, slot);
				}
			});
	}

	bool GameApi::EquipShout(RE::FormID a_actorId, RE::FormID a_shoutId)
	{
		if (a_actorId == 0 || a_shoutId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"EquipShout",
			[a_actorId, a_shoutId]() {
				auto* eq = RE::ActorEquipManager::GetSingleton();
				auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_shoutId);
				auto* shout = form ? form->As<RE::TESShout>() : nullptr;
				if (eq && actor && shout) {
					eq->EquipShout(actor, shout);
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

	std::optional<NearbyRefSnapshot> GameApi::PlaceAtMe(
		RE::FormID a_anchorId,
		RE::FormID a_baseFormId,
		bool       a_forcePersist,
		bool       a_initiallyDisabled)
	{
		if (a_anchorId == 0 || a_baseFormId == 0) return std::nullopt;
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<NearbyRefSnapshot>(
			"PlaceAtMe",
			[a_anchorId, a_baseFormId, a_forcePersist, a_initiallyDisabled]() -> NearbyRefSnapshot {
				auto* anchor = ObjectHandle::ResolveRefrByIdOnGameThread(a_anchorId);
				auto* baseForm = ObjectHandle::ResolveFormByIdOnGameThread(a_baseFormId);
				if (!anchor || (!anchor->GetParentCell() && !anchor->GetWorldspace()) || !baseForm || baseForm->IsDeleted()) {
					return NearbyRefSnapshot{};
				}
				// Vanilla ObjectReference.PlaceAtMe resolves TESLevCharacter/TESLevItem lists
				// before spawning and skips Disable() on Hazards.
				RE::TESBoundObject* boundObj = nullptr;
				RE::TESLeveledList* lvl = nullptr;
				if (auto* lnpc = baseForm->As<RE::TESLevCharacter>(); lnpc) {
					lvl = lnpc;
				} else if (auto* litem = baseForm->As<RE::TESLevItem>(); litem) {
					lvl = litem;
				}
				if (lvl) {
					std::uint16_t level = 1;
					if (auto* pc = RE::PlayerCharacter::GetSingleton(); pc) {
						level = pc->GetLevel();
					}
					RE::BSScrapArray<RE::CALCED_OBJECT> calced;
					lvl->CalculateCurrentFormList(level, 1, calced, 0, true);
					for (const auto& obj : calced) {
						if (auto* b = obj.form ? obj.form->As<RE::TESBoundObject>() : nullptr; b && !b->IsDeleted()) {
							boundObj = b;
							break;
						}
					}
				} else {
					boundObj = baseForm->As<RE::TESBoundObject>();
				}
				if (!boundObj) {
					return NearbyRefSnapshot{};
				}
				auto spawned = anchor->PlaceObjectAtMe(boundObj, a_forcePersist);
				if (spawned && spawned->IsDeleted()) {
					// Now and then the game hands out a reference it has already given up.
					spawned = anchor->PlaceObjectAtMe(boundObj, a_forcePersist);
				}
				if (!spawned || spawned->IsDeleted()) {
					logger::warn("[GameApi] The game placed nothing for {:08X} at {:08X}{}", a_baseFormId, a_anchorId,
						spawned ? " (already deleted)" : "");
					return NearbyRefSnapshot{};
				}
				if (a_initiallyDisabled) {
					const auto* spawnedBase = spawned->GetBaseObject();
					if (!spawnedBase || !spawnedBase->Is(RE::FormType::Hazard)) {
						spawned->Disable();
					}
				}
				float dist = 0.0f;
				if (const auto* player = RE::PlayerCharacter::GetSingleton(); player) {
					dist = player->GetPosition().GetDistance(spawned->GetPosition());
				}
				return BuildNearbyRefSnapshot(spawned.get(), dist);
			});
	}

	std::optional<bool> GameApi::IsInDialogueWithPlayer(RE::FormID a_actorId)
	{
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<bool>(
			"IsInDialogueWithPlayer",
			[a_actorId]() -> bool {
				auto* mtm = RE::MenuTopicManager::GetSingleton();
				if (!mtm || !mtm->menuOpen) {
					return false;
				}
				const auto speakerRef = mtm->speaker.get();
				if (!speakerRef || speakerRef->IsDeleted()) {
					return false;
				}
				return a_actorId == 0 ? true : (speakerRef->GetFormID() == a_actorId);
			});
	}

	std::optional<NearbyRefSnapshot> GameApi::GetDialogueSpeaker()
	{
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<NearbyRefSnapshot>(
			"GetDialogueSpeaker",
			[]() -> NearbyRefSnapshot {
				auto* mtm = RE::MenuTopicManager::GetSingleton();
				if (!mtm || !mtm->menuOpen) {
					return NearbyRefSnapshot{};
				}
				const auto speakerRef = mtm->speaker.get();
				if (!speakerRef || speakerRef->IsDeleted()) {
					return NearbyRefSnapshot{};
				}
				float dist = 0.0f;
				if (const auto* player = RE::PlayerCharacter::GetSingleton(); player) {
					dist = player->GetPosition().GetDistance(speakerRef->GetPosition());
				}
				return BuildNearbyRefSnapshot(speakerRef.get(), dist);
			});
	}

	std::optional<QuestSnapshot> GameApi::GetQuestSnapshot(RE::FormID a_questId)
	{
		if (a_questId == 0) return std::nullopt;
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<QuestSnapshot>(
			"GetQuestSnapshot",
			[a_questId]() -> QuestSnapshot {
				QuestSnapshot out;
				auto*         form = ObjectHandle::ResolveFormByIdOnGameThread(a_questId);
				auto*         quest = form ? form->As<RE::TESQuest>() : nullptr;
				if (!quest) {
					return out;
				}

				const auto id = ObjectHandle::DescribeFormOnGameThread(quest);
				out.valid = true;
				out.formId = id.formId;
				out.stableKey = ObjectHandle::MakeStableFormKey(quest);
				out.editorId = id.editorId;
				out.name = id.name;
				out.currentStage = quest->GetCurrentStageID();
				out.isRunning = quest->IsRunning();
				out.isEnabled = quest->IsEnabled();
				out.isCompleted = quest->IsCompleted();
				out.isActive = quest->IsActive();
				out.isStarting = quest->IsStarting();
				out.isStopping = quest->IsStopping();
				out.isStopped = quest->IsStopped();

				if (quest->executedStages) {
					for (const auto& st : *quest->executedStages) {
						out.executedStages.push_back(st.data.index);
					}
				}

				for (const auto* obj : quest->objectives) {
					if (!obj) continue;
					QuestObjectiveSnapshot os;
					os.index = obj->index;
					const auto rawState = obj->state.get();
					os.state = static_cast<std::uint8_t>(rawState);
					os.stateName = QuestObjectiveStateName(rawState);
					if (const char* txt = obj->displayText.c_str(); txt) {
						os.displayText = txt;
					}
					out.objectives.push_back(std::move(os));
				}

				{
					RE::BSReadLockGuard lk(quest->aliasAccessLock);
					for (const auto* alias : quest->aliases) {
						if (!alias) continue;
						QuestAliasSnapshot as;
						as.aliasId = alias->aliasID;
						if (const char* nm = alias->aliasName.c_str(); nm) {
							as.name = nm;
						}
						if (const char* qt = alias->QType().c_str(); qt) {
							as.type = qt;
						}
						if (const auto it = quest->refAliasMap.find(alias->aliasID);
							it != quest->refAliasMap.end()) {
							if (const auto refPtr = it->second.get(); refPtr) {
								as.refFormId = refPtr->GetFormID();
							}
						}
						out.aliases.push_back(std::move(as));
					}
				}

				return out;
			});
	}

	std::optional<bool> GameApi::IsQuestStageDone(RE::FormID a_questId, std::uint16_t a_stage)
	{
		if (a_questId == 0) return std::nullopt;
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<bool>(
			"IsQuestStageDone",
			[a_questId, a_stage]() -> bool {
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_questId);
				auto* quest = form ? form->As<RE::TESQuest>() : nullptr;
				if (!quest || !quest->executedStages) {
					return false;
				}
				for (const auto& st : *quest->executedStages) {
					if (st.data.index == a_stage) {
						return true;
					}
				}
				return false;
			});
	}

	std::optional<NearbyRefSnapshot> GameApi::GetQuestAliasRef(
		RE::FormID       a_questId,
		std::uint32_t    a_aliasId,
		std::string_view a_aliasName)
	{
		if (a_questId == 0) return std::nullopt;
		std::string nameCopy(a_aliasName);
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<NearbyRefSnapshot>(
			"GetQuestAliasRef",
			[a_questId, a_aliasId, nameCopy = std::move(nameCopy)]() -> NearbyRefSnapshot {
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_questId);
				auto* quest = form ? form->As<RE::TESQuest>() : nullptr;
				const auto resolvedId = ResolveQuestAliasId(quest, a_aliasId, nameCopy);
				if (!quest || !resolvedId.has_value()) {
					return NearbyRefSnapshot{};
				}
				const auto refPtr = quest->GetAliasedRef(*resolvedId).get();
				if (!refPtr || refPtr->IsDeleted()) {
					return NearbyRefSnapshot{};
				}
				float dist = 0.0f;
				if (const auto* player = RE::PlayerCharacter::GetSingleton(); player) {
					dist = player->GetPosition().GetDistance(refPtr->GetPosition());
				}
				return BuildNearbyRefSnapshot(refPtr.get(), dist);
			});
	}

	bool GameApi::SetPosition(RE::FormID a_refId, float a_x, float a_y, float a_z)
	{
		if (a_refId == 0 || !std::isfinite(a_x) || !std::isfinite(a_y) || !std::isfinite(a_z)) {
			return false;
		}
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetPosition",
			[a_refId, a_x, a_y, a_z]() {
				auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
				if (!CanMoveReference(refr)) return;
				MoveRefToImpl(
					refr,
					RE::ObjectRefHandle{},
					refr->GetParentCell(),
					refr->GetWorldspace(),
					RE::NiPoint3{ a_x, a_y, a_z },
					refr->data.angle);
			});
	}

	bool GameApi::SetAngle(RE::FormID a_refId, float a_x, float a_y, float a_z)
	{
		if (a_refId == 0 || !std::isfinite(a_x) || !std::isfinite(a_y) || !std::isfinite(a_z)) {
			return false;
		}
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetAngle",
			[a_refId, a_x, a_y, a_z]() {
				auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
				if (!CanMoveReference(refr)) return;
				// Angles stay in radians (SPF contract), routed through MoveTo_Impl so 3D, Havok,
				// actor heading, and player camera rotate cleanly.
				MoveRefToImpl(
					refr,
					RE::ObjectRefHandle{},
					refr->GetParentCell(),
					refr->GetWorldspace(),
					refr->GetPosition(),
					RE::NiPoint3{ a_x, a_y, a_z });
			});
	}

	bool GameApi::MoveTo(
		RE::FormID a_refId,
		RE::FormID a_targetRefId,
		float      a_offsetX,
		float      a_offsetY,
		float      a_offsetZ)
	{
		if (a_refId == 0 || a_targetRefId == 0 ||
			!std::isfinite(a_offsetX) || !std::isfinite(a_offsetY) || !std::isfinite(a_offsetZ)) {
			return false;
		}
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"MoveTo",
			[a_refId, a_targetRefId, a_offsetX, a_offsetY, a_offsetZ]() {
				auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
				auto* target = ObjectHandle::ResolveRefrByIdOnGameThread(a_targetRefId);
				if (!CanMoveReference(refr) || !target || target->IsDeleted()) return;
				const auto pos = target->GetPosition() + RE::NiPoint3{ a_offsetX, a_offsetY, a_offsetZ };
				MoveRefToImpl(
					refr,
					target->GetHandle(),
					target->GetParentCell(),
					target->GetWorldspace(),
					pos,
					target->data.angle);
			});
	}

	bool GameApi::SetScale(RE::FormID a_refId, float a_scale)
	{
		if (a_refId == 0 || !std::isfinite(a_scale) || a_scale <= 0.0f) {
			return false;
		}
		const float clamped = std::clamp(a_scale, 0.05f, 10.0f);
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetScale",
			[a_refId, clamped]() {
				if (auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
					refr && !refr->IsDeleted()) {
					refr->SetScale(clamped);
				}
			});
	}

	bool GameApi::SetDisabled(RE::FormID a_refId, bool a_disabled)
	{
		if (a_refId == 0 || a_refId == 0x14) {
			return false;
		}
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetDisabled",
			[a_refId, a_disabled]() {
				if (auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
					refr && !refr->IsDeleted()) {
					if (a_disabled) {
						refr->Disable();
					} else {
						refr->Enable(false);
					}
				}
			});
	}

	namespace
	{
		using Clock = std::chrono::steady_clock;

		struct Doomed
		{
			RE::ObjectRefHandle ref;
			Clock::time_point   asked;
			Clock::time_point   hidden;
			bool                isHidden;
		};
		std::vector<Doomed> g_doomed;  // game thread only
		std::atomic<bool>   g_anyDoomed{ false };

		void DeleteDoomed()
		{
			const auto now = Clock::now();
			std::erase_if(g_doomed, [now](Doomed& a_it) {
				const auto ref = a_it.ref.get();
				if (!ref || ref->IsDeleted()) return true;
				if (!a_it.isHidden) {
					const auto* cell = ref->GetParentCell();
					const bool  loading = cell && cell->IsAttached() && !ref->IsDisabled() && !ref->Is3DLoaded();
					if (loading && now - a_it.asked < std::chrono::seconds(3)) return false;
					ref->Disable();
					a_it.isHidden = true;
					a_it.hidden = now;
					return false;
				}
				if (now - a_it.hidden < std::chrono::milliseconds(500)) return false;
				ref->SetDelete(true);
				return true;
			});
			g_anyDoomed = !g_doomed.empty();
		}
	}

	bool GameApi::DeleteReference(RE::FormID a_refId)
	{
		if (a_refId == 0 || a_refId == 0x14) {
			return false;
		}
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"DeleteReference",
			[a_refId]() {
				auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
				if (!refr || refr->IsDeleted()) return;
				if (!refr->As<RE::Actor>()) {
					refr->Disable();
					refr->SetDelete(true);
					return;
				}
				// An actor deleted while its body still loads takes the game down in the movement
				// update: let it load, hide it, delete it a moment later.
				g_doomed.push_back({ refr->CreateRefHandle(), Clock::now(), {}, false });
				g_anyDoomed = true;
				DeleteDoomed();
			});
	}

	void GameApi::OnFrame()
	{
		if (!g_anyDoomed) return;
		static std::atomic<std::int64_t> next{ 0 };
		const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
		auto due = next.load();
		if (now < due || !next.compare_exchange_strong(due, now + 100)) return;
		GameThreadDispatcher::GetSingleton()->PostMutation("DeleteDoomed", DeleteDoomed);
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

	bool GameApi::StartQuest(RE::FormID a_questId)
	{
		if (a_questId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"StartQuest",
			[a_questId]() {
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_questId);
				if (auto* quest = form ? form->As<RE::TESQuest>() : nullptr; quest) {
					quest->Start();
				}
			});
	}

	bool GameApi::StopQuest(RE::FormID a_questId)
	{
		if (a_questId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"StopQuest",
			[a_questId]() {
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_questId);
				// Only queue shutdown for quests that are actually enabled/running.
				if (auto* quest = form ? form->As<RE::TESQuest>() : nullptr; quest && quest->IsEnabled()) {
					quest->Stop();
					if (auto* st = RE::BGSStoryTeller::GetSingleton(); st) {
						st->BeginShutDownQuest(quest);
					}
				}
			});
	}

	bool GameApi::ResetQuest(RE::FormID a_questId)
	{
		if (a_questId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"ResetQuest",
			[a_questId]() {
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_questId);
				if (auto* quest = form ? form->As<RE::TESQuest>() : nullptr; quest) {
					quest->ResetAndUpdate();
				}
			});
	}

	bool GameApi::ForceRefIntoAlias(
		RE::FormID    a_questId,
		std::uint32_t a_aliasId,
		RE::FormID    a_refId,
		std::string   a_aliasName)
	{
		if (a_questId == 0 || a_refId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"ForceRefIntoAlias",
			[a_questId, a_aliasId, a_refId, aliasName = std::move(a_aliasName)]() {
				auto* qForm = ObjectHandle::ResolveFormByIdOnGameThread(a_questId);
				auto* quest = qForm ? qForm->As<RE::TESQuest>() : nullptr;
				auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
				const auto resolvedId = ResolveQuestAliasId(quest, a_aliasId, aliasName);
				if (quest && refr && !refr->IsDeleted() && resolvedId.has_value()) {
					quest->ForceRefIntoAlias(*resolvedId, refr);
				}
			});
	}

	std::optional<float> GameApi::GetGlobalValue(RE::FormID a_globalId)
	{
		if (a_globalId == 0) return std::nullopt;
		struct GlobalResult
		{
			bool  found{ false };
			float value{ 0.0f };
		};
		const auto res = GameThreadDispatcher::GetSingleton()->RunSyncQuery<GlobalResult>(
			"GetGlobalValue",
			[a_globalId]() -> GlobalResult {
				if (auto* glob = RE::TESForm::LookupByID<RE::TESGlobal>(a_globalId); glob) {
					return GlobalResult{ true, glob->value };
				}
				return GlobalResult{};
			});
		if (!res || !res->found) return std::nullopt;
		return res->value;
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

	std::optional<FormDetailsSnapshot> GameApi::GetFormDetails(RE::FormID a_formId)
	{
		if (a_formId == 0) return std::nullopt;
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<FormDetailsSnapshot>(
			"GetFormDetails",
			[a_formId]() -> FormDetailsSnapshot {
				FormDetailsSnapshot out;
				auto*               form = ObjectHandle::ResolveFormByIdOnGameThread(a_formId);
				if (!form || form->IsDeleted()) return out;

				const auto id = ObjectHandle::DescribeFormOnGameThread(form);
				out.valid = true;
				out.formId = id.formId;
				out.localFormId = id.localFormId;
				out.pluginName = id.pluginName;
				out.stableKey = ObjectHandle::MakeStableFormKey(form);
				out.formType = id.formType;
				out.editorId = id.editorId;
				out.name = id.name;

				RE::TESForm* inspectForm = form;
				out.baseFormType = id.formType;
				if (auto* refr = form->AsReference(); refr) {
					if (const char* disp = refr->GetDisplayFullName(); disp && *disp) {
						out.name = disp;
					}
					if (auto* baseObj = refr->GetBaseObject(); baseObj) {
						inspectForm = baseObj;
						out.baseFormType = static_cast<std::uint8_t>(baseObj->GetFormType());
					}
				}

				if (const auto* valForm = inspectForm->As<RE::TESValueForm>(); valForm) {
					out.value = valForm->value;
				}
				if (const auto* wForm = inspectForm->As<RE::TESWeightForm>(); wForm) {
					out.weight = wForm->weight;
				}
				if (const auto* kwForm = inspectForm->As<RE::BGSKeywordForm>(); kwForm) {
					AppendKeywordForm(kwForm, out.keywords, 64);
				}
				if (auto* weap = inspectForm->As<RE::TESObjectWEAP>(); weap) {
					out.attackDamage = weap->GetAttackDamage();
					out.weaponSpeed = weap->GetSpeed();
					out.weaponReach = weap->GetReach();
					out.weaponStagger = weap->GetStagger();
					out.critDamage = weap->GetCritDamage();
				}
				if (auto* armor = inspectForm->As<RE::TESObjectARMO>(); armor) {
					out.armorRating = armor->GetArmorRating();
				}
				if (auto* spell = inspectForm->As<RE::SpellItem>(); spell) {
					out.spellCost = spell->data.costOverride;
					out.spellChargeTime = spell->data.chargeTime;
					out.spellCastDuration = spell->data.castDuration;
					out.spellRange = spell->data.range;
				}
				if (const auto* alch = inspectForm->As<RE::AlchemyItem>(); alch) {
					// The game has no flag for drinks: food that is swallowed with the potion sound is one.
					constexpr RE::FormID kPotionUseSound = 0x000B6435;
					const auto*          sound = alch->data.consumptionSound;
					out.consumeAs = alch->IsPoison() ? "poison" :
					                !alch->IsFood()  ? "potion" :
					                sound && sound->GetFormID() == kPotionUseSound ? "drink" :
					                                                                 "food";
				}
				if (const auto* actor = form->As<RE::Actor>(); actor) {
					if (const auto* race = actor->GetRace(); race) {
						AppendKeywordForm(race, out.keywords, 64);
					}
					out.isEssential = actor->IsEssential();
					out.isProtected = actor->IsProtected();
				} else if (const auto* npc = inspectForm->As<RE::TESNPC>(); npc) {
					out.isEssential = npc->IsEssential();
					out.isProtected = npc->IsProtected();
				}
				return out;
			});
	}

	std::optional<FormSnapshot> GameApi::CloneForm(RE::FormID a_templateFormId, std::string_view a_newEditorId)
	{
		if (a_templateFormId == 0) return std::nullopt;
		std::string editorIdCopy(Core::TrimAscii(a_newEditorId));
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<FormSnapshot>(
			"CloneForm",
			[a_templateFormId, editorIdCopy = std::move(editorIdCopy)]() -> FormSnapshot {
				auto* src = ObjectHandle::ResolveFormByIdOnGameThread(a_templateFormId);
				if (!src || src->IsDeleted() || src->AsReference() != nullptr ||
					src->Is(RE::FormType::Cell, RE::FormType::WorldSpace, RE::FormType::Land, RE::FormType::Quest)) {
					return FormSnapshot{};
				}
				auto* journal = FormJournal::GetSingleton();
				auto* dup = journal->ApplyAndRecord(nlohmann::json{
					{ "op", "clone" }, { "template", journal->KeyForForm(src) }, { "editor_id", editorIdCopy } });
				return dup ? BuildFormSnapshot(dup) : FormSnapshot{};
			});
	}

	bool GameApi::SetGlobalValue(RE::FormID a_globalId, float a_value)
	{
		if (a_globalId == 0 || !std::isfinite(a_value)) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetGlobalValue",
			[a_globalId, a_value]() {
				if (auto* glob = RE::TESForm::LookupByID<RE::TESGlobal>(a_globalId); glob) {
					if ((glob->formFlags & RE::TESGlobal::RecordFlags::kConstant) == 0) {
						glob->value = a_value;
					}
				}
			});
	}

	bool GameApi::SetGameHour(float a_hour)
	{
		if (!std::isfinite(a_hour)) return false;
		float wrapped = std::fmod(a_hour, 24.0f);
		if (wrapped < 0.0f) wrapped += 24.0f;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetGameHour",
			[wrapped]() {
				if (auto* cal = RE::Calendar::GetSingleton(); cal && cal->gameHour) {
					cal->gameHour->value = wrapped;
				}
			});
	}

	bool GameApi::SetTimeScale(float a_scale)
	{
		if (!std::isfinite(a_scale) || a_scale < 0.0f) return false;
		const float clamped = std::clamp(a_scale, 0.0f, 10000.0f);
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetTimeScale",
			[clamped]() {
				if (auto* cal = RE::Calendar::GetSingleton(); cal && cal->timeScale) {
					cal->timeScale->value = clamped;
				}
			});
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

	bool GameApi::ForceWeather(RE::FormID a_weatherId, bool a_override)
	{
		if (a_weatherId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"ForceWeather",
			[a_weatherId, a_override]() {
				auto* sky = RE::Sky::GetSingleton();
				auto* weather = RE::TESForm::LookupByID<RE::TESWeather>(a_weatherId);
				if (sky && weather) {
					sky->ForceWeather(weather, a_override);
				}
			});
	}

	bool GameApi::ReleaseWeatherOverride()
	{
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"ReleaseWeatherOverride",
			[]() {
				if (auto* sky = RE::Sky::GetSingleton(); sky) {
					sky->ReleaseWeatherOverride();
				}
			});
	}

	bool GameApi::SetActivationBlocked(RE::FormID a_refId, bool a_blocked)
	{
		if (a_refId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetActivationBlocked",
			[a_refId, a_blocked]() {
				if (auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId); refr && !refr->IsDeleted()) {
					// Vanilla ObjectReference.BlockActivation adds kGameOnlyExtra so blocked state saves.
					refr->AddChange(RE::TESObjectREFR::ChangeFlags::kGameOnlyExtra);
					refr->SetActivationBlocked(a_blocked);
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

	RE::BGSKeyword* GameApi::ResolveKeywordOnGameThread(std::string_view a_spec)
	{
		return ResolveKeywordSpec(a_spec);
	}

	namespace
	{
		// Journal an edit of a BASE form (persisted per save via the cosave; see FormJournal).
		void JournalEdit(RE::TESForm* a_form, nlohmann::json a_op)
		{
			if (auto* refr = a_form ? a_form->AsReference() : nullptr; refr && refr->GetBaseObject()) {
				a_form = refr->GetBaseObject();
			}
			if (!a_form || a_form->IsDeleted()) return;
			auto* journal = FormJournal::GetSingleton();
			a_op["form"] = journal->KeyForForm(a_form);
			journal->ApplyAndRecord(std::move(a_op));
		}
	}

	bool GameApi::SetFormName(RE::FormID a_formId, std::string a_name)
	{
		if (a_formId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetFormName",
			[a_formId, name = std::move(a_name)]() {
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_formId);
				if (!form || form->IsDeleted()) return;
				if (auto* refr = form->AsReference(); refr) {
					refr->SetDisplayName(RE::BSFixedString(name), true);  // saved by the game itself
				} else {
					JournalEdit(form, nlohmann::json{ { "op", "name" }, { "value", name } });
				}
			});
	}

	bool GameApi::SetFormValue(RE::FormID a_formId, std::int32_t a_value)
	{
		if (a_formId == 0 || a_value < 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetFormValue",
			[a_formId, a_value]() {
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_formId);
				if (!form || form->IsDeleted()) return;
				JournalEdit(form, nlohmann::json{ { "op", "value" }, { "value", a_value } });
			});
	}

	bool GameApi::SetFormWeight(RE::FormID a_formId, float a_weight)
	{
		if (a_formId == 0 || !std::isfinite(a_weight) || a_weight < 0.0f) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetFormWeight",
			[a_formId, a_weight]() {
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_formId);
				if (!form || form->IsDeleted()) return;
				JournalEdit(form, nlohmann::json{ { "op", "weight" }, { "value", a_weight } });
			});
	}

	bool GameApi::AddKeywordToForm(RE::FormID a_formId, std::string a_keywordSpec)
	{
		if (a_formId == 0 || Core::TrimAscii(a_keywordSpec).empty()) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"AddKeywordToForm",
			[a_formId, spec = std::move(a_keywordSpec)]() {
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_formId);
				if (!form || !ResolveKeywordSpec(spec) || form->IsDeleted()) return;
				JournalEdit(form, nlohmann::json{ { "op", "kw_add" }, { "keyword", spec } });
			});
	}

	bool GameApi::RemoveKeywordFromForm(RE::FormID a_formId, std::string a_keywordSpec)
	{
		if (a_formId == 0 || Core::TrimAscii(a_keywordSpec).empty()) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"RemoveKeywordFromForm",
			[a_formId, spec = std::move(a_keywordSpec)]() {
				auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_formId);
				if (!form || !ResolveKeywordSpec(spec) || form->IsDeleted()) return;
				JournalEdit(form, nlohmann::json{ { "op", "kw_remove" }, { "keyword", spec } });
			});
	}

	bool GameApi::EditWeapon(
		RE::FormID                   a_weaponId,
		std::optional<std::uint16_t> a_damage,
		std::optional<float>         a_speed,
		std::optional<float>         a_reach,
		std::optional<float>         a_stagger,
		std::optional<std::uint16_t> a_critDamage)
	{
		if (a_weaponId == 0) return false;
		if (a_speed && (!std::isfinite(*a_speed) || *a_speed <= 0.0f)) return false;
		if (a_reach && (!std::isfinite(*a_reach) || *a_reach <= 0.0f)) return false;
		if (a_stagger && (!std::isfinite(*a_stagger) || *a_stagger < 0.0f)) return false;

		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"EditWeapon",
			[a_weaponId, a_damage, a_speed, a_reach, a_stagger, a_critDamage]() {
				nlohmann::json op{ { "op", "weapon" } };
				if (a_damage) op["damage"] = *a_damage;
				if (a_speed) op["speed"] = *a_speed;
				if (a_reach) op["reach"] = *a_reach;
				if (a_stagger) op["stagger"] = *a_stagger;
				if (a_critDamage) op["crit"] = *a_critDamage;
				JournalEdit(ObjectHandle::ResolveFormByIdOnGameThread(a_weaponId), std::move(op));
			});
	}

	bool GameApi::EditArmor(RE::FormID a_armorId, float a_armorRating)
	{
		if (a_armorId == 0 || !std::isfinite(a_armorRating) || a_armorRating < 0.0f) return false;
		const auto scaled = static_cast<std::uint32_t>(std::lround(std::clamp(a_armorRating, 0.0f, 100000.0f) * 100.0f));
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"EditArmor",
			[a_armorId, scaled]() {
				JournalEdit(ObjectHandle::ResolveFormByIdOnGameThread(a_armorId),
					nlohmann::json{ { "op", "armor" }, { "rating", scaled } });
			});
	}

	bool GameApi::EditSpell(
		RE::FormID                  a_spellId,
		std::optional<std::int32_t> a_costOverride,
		std::optional<float>        a_chargeTime,
		std::optional<float>        a_castDuration,
		std::optional<float>        a_range)
	{
		if (a_spellId == 0) return false;
		if (a_costOverride && *a_costOverride < 0) return false;
		if (a_chargeTime && (!std::isfinite(*a_chargeTime) || *a_chargeTime < 0.0f)) return false;
		if (a_castDuration && (!std::isfinite(*a_castDuration) || *a_castDuration < 0.0f)) return false;
		if (a_range && (!std::isfinite(*a_range) || *a_range < 0.0f)) return false;

		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"EditSpell",
			[a_spellId, a_costOverride, a_chargeTime, a_castDuration, a_range]() {
				nlohmann::json op{ { "op", "spell" } };
				if (a_costOverride) op["cost"] = *a_costOverride;
				if (a_chargeTime) op["charge"] = *a_chargeTime;
				if (a_castDuration) op["duration"] = *a_castDuration;
				if (a_range) op["range"] = *a_range;
				JournalEdit(RE::TESForm::LookupByID(a_spellId), std::move(op));
			});
	}
}
