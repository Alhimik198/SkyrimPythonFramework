#include "GameApiShared.h"
#include "Core/StringUtils.h"
#include "Engine/FormJournal.h"
#include "Engine/GameThreadDispatcher.h"
#include "Engine/ObjectHandle.h"

namespace SPF::Engine
{
	using namespace Shared;

	using Core::ToLowerAscii;

	namespace
	{
		std::atomic<std::shared_ptr<const std::unordered_map<std::string, RE::ActorValue>>> g_avNameCache;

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
				// Food and potions keep their price elsewhere, or have it counted from the effects
				if (inspectForm->Is(RE::FormType::AlchemyItem)) out.value = inspectForm->GetGoldValue();
				if (const auto* wForm = inspectForm->As<RE::TESWeightForm>(); wForm) {
					out.weight = wForm->weight;
				}
				if (const auto* model = inspectForm->As<RE::TESModel>(); model) {
					if (const char* path = model->GetModel(); path) out.model = path;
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
					out.armorSlots = armor->GetSlotMask().underlying();
				}
				if (auto* spell = inspectForm->As<RE::SpellItem>(); spell) {
					out.spellCost = spell->data.costOverride;
					out.spellChargeTime = spell->data.chargeTime;
					out.spellCastDuration = spell->data.castDuration;
					out.spellRange = spell->data.range;
				}
				if (const auto* furn = inspectForm->As<RE::TESFurniture>(); furn) {
					// The Creation Kit marks beds as beds; every other seat, stools and counters
					// included, only as something to sit on.
					using Marker = RE::TESFurniture::ActiveMarker;
					out.furnitureUse = furn->furnFlags.any(Marker::kCanSleep) ? "sleep" :
					                   furn->furnFlags.any(Marker::kCanSit)   ? "sit" :
					                                                            "lean";
					out.furniturePlaces = std::max(1, std::popcount(static_cast<std::uint32_t>(furn->furnFlags.underlying()) & 0x00FFFFFFu));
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

	RE::BGSKeyword* GameApi::ResolveKeywordOnGameThread(std::string_view a_spec)
	{
		return ResolveKeywordSpec(a_spec);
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
