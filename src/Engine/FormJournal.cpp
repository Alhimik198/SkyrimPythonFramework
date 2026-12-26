#include "Engine/FormJournal.h"

#include "Core/Diagnostics.h"
#include "Core/Paths.h"
#include "Core/StringUtils.h"
#include "Engine/EventBridge.h"
#include "Engine/GameApi.h"
#include "Engine/ObjectHandle.h"
#include "Engine/SaveRules.h"

namespace SPF::Engine
{
	namespace
	{
		RE::TESForm* BaseOf(RE::TESForm* a_form)
		{
			if (auto* refr = a_form ? a_form->AsReference() : nullptr; refr && refr->GetBaseObject()) {
				return refr->GetBaseObject();
			}
			return a_form;
		}

		template <class T>
		std::optional<T> Opt(const nlohmann::json& a_op, const char* a_key)
		{
			if (a_op.contains(a_key) && !a_op[a_key].is_null()) return a_op[a_key].get<T>();
			return std::nullopt;
		}
	}

	FormJournal* FormJournal::GetSingleton()
	{
		static FormJournal singleton;
		return &singleton;
	}

	std::string FormJournal::KeyForForm(const RE::TESForm* a_form) const
	{
		if (!a_form) return {};
		std::scoped_lock lk(mutex_);
		if (const auto it = cloneKeys_.find(a_form->GetFormID()); it != cloneKeys_.end()) {
			return it->second;
		}
		return ObjectHandle::MakeStableFormKey(a_form);
	}

	RE::TESForm* FormJournal::ResolveKey(std::string_view a_key) const
	{
		if (a_key.starts_with("clone:")) {
			std::scoped_lock lk(mutex_);
			const auto it = clones_.find(std::string(a_key));
			return it != clones_.end() ? RE::TESForm::LookupByID(it->second) : nullptr;
		}
		return ObjectHandle::ResolveStableFormKeyOnGameThread(a_key);
	}

	void FormJournal::CaptureOriginal(RE::TESForm* a_form, const std::string& a_field, nlohmann::json a_value)
	{
		const auto id = a_form->GetFormID();
		for (const auto& [fid, fv] : originals_) {
			if (fid == id && fv.first == a_field) return;  // keep the FIRST (true) original
		}
		originals_.push_back({ id, { a_field, std::move(a_value) } });
	}

	namespace
	{
		// CreateDuplicateForm/Copy leave a weapon's DNAM/model/1st-person data unset (it equips as fists,
		// invisible in hand). Copy the visual/behavioural fields from the template explicitly.
		// Clones get ids from a reserved block at the top of the range a save can reference
		// (created refs keep 22 bits: FF000000-FF3FFFFF). The game's own counter starts near
		// FF000800 and never gets this high in practice, so the same ids are free in every
		// session and persistent_clones can restore them without colliding with other mods.
		constexpr RE::FormID kCloneIdFirst = 0xFF3E0000;
		constexpr RE::FormID kCloneIdLast = 0xFF3FFFFF;

		RE::FormID AllocateCloneId()
		{
			static RE::FormID next = kCloneIdFirst;
			for (std::uint32_t tries = 0; tries <= kCloneIdLast - kCloneIdFirst; ++tries) {
				const auto id = next;
				next = next >= kCloneIdLast ? kCloneIdFirst : next + 1;
				if (!RE::TESForm::LookupByID(id)) return id;
			}
			return 0;
		}

		thread_local bool t_moving = false;  // the new id comes from us
		void SetId(RE::TESForm* a_form, RE::FormID a_id)
		{
			t_moving = true;
			a_form->SetFormID(a_id, false);
			t_moving = false;
		}

		// Moves a fresh duplicate into the reserved block. Keeps the game-assigned id on failure.
		void MoveToCloneRange(RE::TESForm* a_dup, RE::FormID a_id = 0)
		{
			if (!a_dup) return;
			const auto id = a_id ? a_id : AllocateCloneId();
			if (!id) return;
			SetId(a_dup, id);
		}

		template <class... Comps, class Form>
		void CopyComponents(Form* a_dst, Form* a_src)
		{
			(static_cast<Comps*>(a_dst)->CopyComponent(static_cast<Comps*>(a_src)), ...);
		}

		// TESForm::Copy (0x195370) is an empty no-op on WEAP/AMMO/BOOK/MISC/LIGH, so
		// CreateDuplicateForm leaves components and type-specific data uncopied. Copy all
		// BaseFormComponents (via virtual CopyComponent) and record data from the template.
		void FixupClonedForm(RE::TESForm* a_dup, RE::TESForm* a_tmpl)
		{
			if (!a_dup || !a_tmpl || a_dup == a_tmpl) return;

			if (auto* d = a_dup->As<RE::TESObjectWEAP>(); d) {
				auto* t = a_tmpl->As<RE::TESObjectWEAP>();
				if (!t) return;
				d->boundData = t->boundData;
				CopyComponents<
					RE::TESFullName,
					RE::TESModelTextureSwap,
					RE::TESIcon,
					RE::TESEnchantableForm,
					RE::TESValueForm,
					RE::TESWeightForm,
					RE::TESAttackDamageForm,
					RE::BGSDestructibleObjectForm,
					RE::BGSEquipType,
					RE::BGSMessageIcon,
					RE::BGSPickupPutdownSounds,
					RE::BGSBlockBashData,
					RE::BGSKeywordForm,
					RE::TESDescription>(d, t);
				// Never shared: a clone reused for another template would write into this one's bow.
				auto*       ownRanged = d->weaponData.rangedData;
				const auto* ranged = t->weaponData.rangedData;
				if (ranged && (!ownRanged || ownRanged == ranged)) ownRanged = RE::calloc<RE::TESObjectWEAP::RangedData>(1);
				d->weaponData = t->weaponData;
				d->weaponData.rangedData = ownRanged;
				if (ownRanged && ranged) *ownRanged = *ranged;
				d->criticalData = t->criticalData;
				if (!d->scopeArt) d->scopeArt = t->scopeArt;
				d->firstPersonModelObject = t->firstPersonModelObject;
				d->impactDataSet = t->impactDataSet;
				d->attackSound = t->attackSound;
				d->attackSound2D = t->attackSound2D;
				d->attackLoopSound = t->attackLoopSound;
				d->attackFailSound = t->attackFailSound;
				d->idleSound = t->idleSound;
				d->equipSound = t->equipSound;
				d->unequipSound = t->unequipSound;
				d->templateWeapon = t->templateWeapon;
				d->embeddedNode = t->embeddedNode;
				d->soundLevel = t->soundLevel;
				return;
			}

			if (auto* d = a_dup->As<RE::TESAmmo>(); d) {
				auto* t = a_tmpl->As<RE::TESAmmo>();
				if (!t) return;
				d->boundData = t->boundData;
				CopyComponents<
					RE::TESFullName,
					RE::TESModelTextureSwap,
					RE::TESIcon,
					RE::BGSMessageIcon,
					RE::TESValueForm
#if defined(EXCLUSIVE_SKYRIM_FLAT)
					,
					RE::TESWeightForm
#endif
					>(d, t);
				if (auto* dst = d->AsDestructibleObjectForm(); dst && t->AsDestructibleObjectForm()) {
					dst->CopyComponent(t->AsDestructibleObjectForm());
				}
				if (auto* dst = d->AsPickupPutdownSoundsForm(); dst && t->AsPickupPutdownSoundsForm()) {
					dst->CopyComponent(t->AsPickupPutdownSoundsForm());
				}
				if (auto* dst = d->AsDescriptionForm(); dst && t->AsDescriptionForm()) {
					dst->CopyComponent(t->AsDescriptionForm());
				}
				if (auto* dst = d->AsKeywordForm(); dst && t->AsKeywordForm()) {
					dst->CopyComponent(t->AsKeywordForm());
				}
				d->GetRuntimeData().data = t->GetRuntimeData().data;
				d->GetRuntimeData().shortDesc = t->GetRuntimeData().shortDesc;
				return;
			}

			if (auto* d = a_dup->As<RE::TESObjectBOOK>(); d) {
				auto* t = a_tmpl->As<RE::TESObjectBOOK>();
				if (!t) return;
				d->boundData = t->boundData;
				CopyComponents<
					RE::TESFullName,
					RE::TESModelTextureSwap,
					RE::TESIcon,
					RE::TESValueForm,
					RE::TESWeightForm,
					RE::TESDescription,
					RE::BGSDestructibleObjectForm,
					RE::BGSMessageIcon,
					RE::BGSPickupPutdownSounds,
					RE::BGSKeywordForm>(d, t);
				d->data = t->data;
				d->inventoryModel = t->inventoryModel;
				d->itemCardDescription.CopyComponent(&t->itemCardDescription);
				return;
			}

			if (auto* d = a_dup->As<RE::TESObjectMISC>(); d) {
				auto* t = a_tmpl->As<RE::TESObjectMISC>();
				if (!t) return;
				d->boundData = t->boundData;
				CopyComponents<
					RE::TESFullName,
					RE::TESModelTextureSwap,
					RE::TESIcon,
					RE::TESValueForm,
					RE::TESWeightForm,
					RE::BGSDestructibleObjectForm,
					RE::BGSMessageIcon,
					RE::BGSPickupPutdownSounds,
					RE::BGSKeywordForm>(d, t);
				if (auto* gem = a_dup->As<RE::TESSoulGem>(); gem) {
					if (const auto* from = a_tmpl->As<RE::TESSoulGem>(); from) {
						gem->linkedSoulGem = from->linkedSoulGem;
						gem->currentSoul = from->currentSoul;
						gem->soulCapacity = from->soulCapacity;
					}
				}
				return;
			}

			if (auto* d = a_dup->As<RE::TESObjectLIGH>(); d) {
				auto* t = a_tmpl->As<RE::TESObjectLIGH>();
				if (!t) return;
				d->boundData = t->boundData;
				CopyComponents<
					RE::TESFullName,
					RE::TESModelTextureSwap,
					RE::TESIcon,
					RE::BGSMessageIcon,
					RE::TESWeightForm,
					RE::TESValueForm,
					RE::BGSDestructibleObjectForm,
					RE::BGSEquipType>(d, t);
				d->data = t->data;
				d->fade = t->fade;
				d->sound = t->sound;
				d->emittanceColor = t->emittanceColor;
				d->lensFlare = t->lensFlare;
			}
		}
	}

	void FormJournal::Pool(const std::string& a_poolKey, RE::FormID a_id)
	{
		std::erase_if(clonePool_, [a_id](const auto& a_it) { return a_it.second == a_id; });
		clonePool_[a_poolKey] = a_id;
	}

	bool FormJournal::IsOurs(const RE::TESForm* a_form) const
	{
		const auto it = a_form ? made_.find(a_form->GetFormID()) : made_.end();
		return it != made_.end() && it->second == a_form;
	}

	bool FormJournal::MoveClone(RE::FormID a_from, RE::FormID a_to)
	{
		auto*      form = RE::TESForm::LookupByID(a_from);
		const auto to = a_to ? a_to : AllocateCloneId();
		if (!IsOurs(form) || !to || RE::TESForm::LookupByID(to)) return false;
		SetId(form, to);
		if (RE::TESForm::LookupByID(to) != form || RE::TESForm::LookupByID(a_from) == form) {
			logger::error("[FormJournal] clone {:08X} could not be moved to {:08X}", a_from, to);
			return false;
		}
		made_.erase(a_from);
		made_[to] = form;
		for (auto& [key, id] : clonePool_) {
			if (id == a_from) id = to;
		}
		return true;
	}

	RE::TESForm* FormJournal::Apply(const nlohmann::json& a_op, bool a_capture)
	{
		const auto op = a_op.value("op", "");
		if (op == "clone") {
			const auto key = a_op.value("key", "");
			auto*      tmpl = ResolveKey(a_op.value("template", ""));
			if (!tmpl || key.empty()) return nullptr;
			const auto   poolKey = std::format("{}|{}", tmpl->GetFormID(), key);
			RE::TESForm* dup = nullptr;
			if (const auto it = clonePool_.find(poolKey); it != clonePool_.end()) {
				dup = RE::TESForm::LookupByID(it->second);
				// Reuse only clones with a stable id: the reserved block, or one persistent_clones
				// just restored for this load. Older game-assigned ids would collide next session.
				const bool stableId = (it->second >= kCloneIdFirst && it->second <= kCloneIdLast) || preloadedIds_.contains(it->second);
				if (!stableId) dup = nullptr;
				// Another clone of this very save lives under the same id.
				if (const auto user = cloneKeys_.find(it->second); user != cloneKeys_.end() && user->second != key) dup = nullptr;
				if (dup && dup != tmpl) {
					// A pooled duplicate still carries the state of the save that created it
					// (template edits made before cloning there). Refresh it from the template,
					// which Revert() restored and this save's earlier ops have re-edited.
					dup->Copy(tmpl);
				}
			}
			if (!dup) {
				dup = tmpl->CreateDuplicateForm(false, nullptr);
				if (!dup) return nullptr;
				MoveToCloneRange(dup);
				made_[dup->GetFormID()] = dup;
				Pool(poolKey, dup->GetFormID());
			}
			FixupClonedForm(dup, tmpl);
			const auto editorId = a_op.value("editor_id", "");
			if (!editorId.empty() && RE::TESForm::LookupByEditorID(editorId) == nullptr) {
				dup->SetFormEditorID(editorId.c_str());
				cloneEditorIds_[dup->GetFormID()] = editorId;
			}
			clones_[key] = dup->GetFormID();
			cloneKeys_[dup->GetFormID()] = key;
			return dup;
		}

		auto* form = BaseOf(ResolveKey(a_op.value("form", "")));
		if (!form || form->IsDeleted()) return nullptr;

		if (op == "name") {
			auto* fn = form->As<RE::TESFullName>();
			if (!fn) return nullptr;
			if (a_capture) CaptureOriginal(form, "name", fn->GetFullName() ? fn->GetFullName() : "");
			fn->SetFullName(a_op.value("value", "").c_str());
		} else if (op == "value") {
			auto* v = form->As<RE::TESValueForm>();
			if (!v) return nullptr;
			if (a_capture) CaptureOriginal(form, "value", v->value);
			v->value = a_op.value("value", 0);
		} else if (op == "weight") {
			auto* w = form->As<RE::TESWeightForm>();
			if (!w) return nullptr;
			if (a_capture) CaptureOriginal(form, "weight", w->weight);
			w->weight = a_op.value("value", 0.0f);
		} else if (op == "kw_add" || op == "kw_remove") {
			auto* kwForm = form->As<RE::BGSKeywordForm>();
			RE::BGSKeyword* kw = nullptr;
			if (const auto kwKey = a_op.value("keyword_key", ""); !kwKey.empty()) {
				// Load-order independent key ("Plugin.esp|0x000800") recorded at edit time.
				if (auto* f = ObjectHandle::ResolveStableFormKeyOnGameThread(kwKey)) kw = f->As<RE::BGSKeyword>();
			}
			if (!kw) kw = GameApi::ResolveKeywordOnGameThread(a_op.value("keyword", ""));
			if (!kwForm || !kw) return nullptr;
			if (a_capture) CaptureOriginal(form, std::format("kw:{:08X}", kw->GetFormID()), kwForm->HasKeyword(kw));
			if (op == "kw_add") kwForm->AddKeyword(kw);
			else kwForm->RemoveKeyword(kw);
		} else if (op == "weapon") {
			auto* weap = form->As<RE::TESObjectWEAP>();
			if (!weap) return nullptr;
			if (a_capture) {
				CaptureOriginal(form, "weap", nlohmann::json{ { "damage", weap->attackDamage }, { "speed", weap->weaponData.speed },
					{ "reach", weap->weaponData.reach }, { "stagger", weap->weaponData.staggerValue }, { "crit", weap->criticalData.damage } });
			}
			if (auto v = Opt<std::uint16_t>(a_op, "damage")) weap->attackDamage = *v;
			if (auto v = Opt<float>(a_op, "speed")) weap->weaponData.speed = *v;
			if (auto v = Opt<float>(a_op, "reach")) weap->weaponData.reach = *v;
			if (auto v = Opt<float>(a_op, "stagger")) weap->weaponData.staggerValue = *v;
			if (auto v = Opt<std::uint16_t>(a_op, "crit")) weap->criticalData.damage = *v;
		} else if (op == "armor") {
			auto* armor = form->As<RE::TESObjectARMO>();
			if (!armor) return nullptr;
			if (a_capture) CaptureOriginal(form, "armor", armor->armorRating);
			armor->armorRating = a_op.value("rating", 0u);
		} else if (op == "spell") {
			auto* spell = form->As<RE::SpellItem>();
			if (!spell) return nullptr;
			if (a_capture) {
				CaptureOriginal(form, "spell", nlohmann::json{ { "cost", spell->data.costOverride },
					{ "cost_flag", spell->data.flags.all(RE::SpellItem::SpellFlag::kCostOverride) },
					{ "charge", spell->data.chargeTime }, { "duration", spell->data.castDuration }, { "range", spell->data.range } });
			}
			if (auto v = Opt<std::int32_t>(a_op, "cost")) {
				spell->data.costOverride = *v;
				spell->data.flags.set(RE::SpellItem::SpellFlag::kCostOverride);
			}
			if (auto v = Opt<float>(a_op, "charge")) spell->data.chargeTime = *v;
			if (auto v = Opt<float>(a_op, "duration")) spell->data.castDuration = *v;
			if (auto v = Opt<float>(a_op, "range")) spell->data.range = *v;
		} else {
			return nullptr;
		}
		return form;
	}

	RE::TESForm* FormJournal::ApplyAndRecord(nlohmann::json a_op)
	{
		std::scoped_lock lk(mutex_);
		if (a_op.value("op", "") == "clone" && a_op.value("key", "").empty()) {
			a_op["key"] = std::format("clone:{}", nextCloneSeq_++);
		}
		auto* form = Apply(a_op, true);
		if (form) {
			const auto op = a_op.value("op", "");
			if ((op == "kw_add" || op == "kw_remove") && !a_op.contains("keyword_key")) {
				if (auto* kw = GameApi::ResolveKeywordOnGameThread(a_op.value("keyword", ""))) {
					a_op["keyword_key"] = ObjectHandle::MakeStableFormKey(kw);
				}
			}
			SaveRules::Compact(ops_, a_op);
			ops_.push_back(std::move(a_op));
		}
		return form;
	}

	void FormJournal::Revert()
	{
		std::scoped_lock lk(mutex_);
		// Restore originals in reverse order of capture.
		for (auto it = originals_.rbegin(); it != originals_.rend(); ++it) {
			auto* form = RE::TESForm::LookupByID(it->first);
			if (!form) continue;
			const auto& field = it->second.first;
			const auto& v = it->second.second;
			if (field == "name") {
				if (auto* fn = form->As<RE::TESFullName>()) fn->SetFullName(v.get<std::string>().c_str());
			} else if (field == "value") {
				if (auto* f = form->As<RE::TESValueForm>()) f->value = v.get<std::int32_t>();
			} else if (field == "weight") {
				if (auto* f = form->As<RE::TESWeightForm>()) f->weight = v.get<float>();
			} else if (field.starts_with("kw:")) {
				auto* kwForm = form->As<RE::BGSKeywordForm>();
				auto* kw = RE::TESForm::LookupByID<RE::BGSKeyword>(static_cast<RE::FormID>(std::stoul(field.substr(3), nullptr, 16)));
				if (kwForm && kw) {
					if (v.get<bool>()) kwForm->AddKeyword(kw);
					else kwForm->RemoveKeyword(kw);
				}
			} else if (field == "weap") {
				if (auto* w = form->As<RE::TESObjectWEAP>()) {
					w->attackDamage = v["damage"].get<std::uint16_t>();
					w->weaponData.speed = v["speed"].get<float>();
					w->weaponData.reach = v["reach"].get<float>();
					w->weaponData.staggerValue = v["stagger"].get<float>();
					w->criticalData.damage = v["crit"].get<std::uint16_t>();
				}
			} else if (field == "armor") {
				if (auto* a = form->As<RE::TESObjectARMO>()) a->armorRating = v.get<std::uint32_t>();
			} else if (field == "spell") {
				if (auto* s = form->As<RE::SpellItem>()) {
					s->data.costOverride = v["cost"].get<std::int32_t>();
					if (v["cost_flag"].get<bool>()) s->data.flags.set(RE::SpellItem::SpellFlag::kCostOverride);
					else s->data.flags.reset(RE::SpellItem::SpellFlag::kCostOverride);
					s->data.chargeTime = v["charge"].get<float>();
					s->data.castDuration = v["duration"].get<float>();
					s->data.range = v["range"].get<float>();
				}
			}
		}
		// Editor ids given to pooled clones belong to that save; unregister them so a later save
		// cannot find a clone it never created via LookupByEditorID.
		if (!cloneEditorIds_.empty()) {
			const auto& [map, lock] = RE::TESForm::GetAllFormsByEditorID();
			if (map) {
				const RE::BSWriteLockGuard guard{ lock };
				for (const auto& [fid, edid] : cloneEditorIds_) {
					const auto it = map->find(RE::BSFixedString(edid));
					if (it != map->end() && it->second && it->second->GetFormID() == fid) {
						map->erase(it);
					}
				}
			}
			cloneEditorIds_.clear();
		}
		originals_.clear();
		ops_.clear();
		pendingReplay_.clear();
		clones_.clear();
		cloneKeys_.clear();
		nextCloneSeq_ = 1;
	}

	void FormJournal::Save(SKSE::SerializationInterface* a_intfc)
	{
		std::string blob;
		{
			std::scoped_lock lk(mutex_);
			// Saved before the deferred replay ran (autosave on load / instant quicksave): the
			// journal still lives in pendingReplay_, so persist that instead of an empty list.
			auto all = ops_;
			all.insert(all.end(), pendingReplay_.begin(), pendingReplay_.end());
			// Remember each clone's live FormID so persistent_clones can recreate it under the
			// same id before the save's inventories (which reference that id) are read.
			for (auto& op : all) {
				if (op.value("op", "") != "clone") continue;
				if (const auto it = clones_.find(op.value("key", "")); it != clones_.end()) op["form_id"] = it->second;
			}
			blob = nlohmann::json{ { "next_clone_seq", nextCloneSeq_ }, { "ops", all } }.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
		}
		if (!a_intfc->OpenRecord(kRecordType, kVersion)) {
			logger::error("[FormJournal] OpenRecord failed.");
			return;
		}
		const auto len = static_cast<std::uint32_t>(blob.size());
		a_intfc->WriteRecordData(&len, sizeof(len));
		if (len) a_intfc->WriteRecordData(blob.data(), len);
	}

	void FormJournal::Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t)
	{
		if (a_version != kVersion) {
			logger::warn("[FormJournal] Unsupported journal version {} (expected {}); form edits not restored.", a_version, kVersion);
			return;
		}
		std::uint32_t len = 0;
		if (a_intfc->ReadRecordData(&len, sizeof(len)) != sizeof(len) || len > (64u << 20)) {
			logger::error("[FormJournal] Corrupt journal record header; form edits not restored.");
			return;
		}
		std::string blob(len, '\0');
		if (len && a_intfc->ReadRecordData(blob.data(), len) != len) {
			logger::error("[FormJournal] The journal record is cut short; form edits not restored.");
			return;
		}
		try {
			const auto j = nlohmann::json::parse(blob);
			std::scoped_lock lk(mutex_);
			pendingReplay_ = j.value("ops", std::vector<nlohmann::json>{});
			nextCloneSeq_ = j.value("next_clone_seq", 1u);
		} catch (const std::exception& e) {
			logger::error("[FormJournal] Failed to parse journal: {}", e.what());
		}
	}

	namespace
	{
		std::optional<std::filesystem::path> CosavePathFor(std::string_view a_saveName)
		{
			auto logDir = SKSE::log::log_directory();  // <Documents>\My Games\<game>\SKSE
			if (!logDir || a_saveName.empty()) return std::nullopt;
			std::string name(a_saveName);
			if (name.size() >= 4 && _stricmp(name.c_str() + name.size() - 4, ".ess") == 0) name.resize(name.size() - 4);
			std::string sub = "Saves";
			if (auto* setting = RE::GetINISetting("sLocalSavePath:General"); setting && setting->GetType() == RE::Setting::Type::kString) {
				if (const char* v = setting->GetString(); v && *v) sub = v;
			}
			while (!sub.empty() && (sub.back() == '\\' || sub.back() == '/')) sub.pop_back();
			return logDir->parent_path() / std::filesystem::u8path(sub) / std::filesystem::u8path(name + ".skse");
		}

		// Reads one record of one plugin from an SKSE cosave (format: skse64 Serialization.cpp).
		std::optional<std::string> ReadCosaveRecord(const std::filesystem::path& a_path, std::uint32_t a_pluginUid,
			std::uint32_t a_type, std::uint32_t a_version)
		{
			std::ifstream in(a_path, std::ios::binary);
			if (!in) return std::nullopt;
			auto rd = [&in](std::uint32_t& v) { return static_cast<bool>(in.read(reinterpret_cast<char*>(&v), sizeof(v))); };
			std::uint32_t sig = 0, fmt = 0, skseVer = 0, rtVer = 0, numPlugins = 0;
			if (!rd(sig) || !rd(fmt) || !rd(skseVer) || !rd(rtVer) || !rd(numPlugins) || fmt != 1 || numPlugins > 4096) return std::nullopt;
			for (std::uint32_t p = 0; p < numPlugins; ++p) {
				std::uint32_t uid = 0, numChunks = 0, length = 0;
				if (!rd(uid) || !rd(numChunks) || !rd(length)) return std::nullopt;
				const auto pluginStart = in.tellg();
				if (uid == a_pluginUid) {
					for (std::uint32_t c = 0; c < numChunks; ++c) {
						std::uint32_t type = 0, version = 0, clen = 0;
						if (!rd(type) || !rd(version) || !rd(clen) || clen > (64u << 20)) return std::nullopt;
						if (type == a_type && version == a_version) {
							std::string data(clen, '\0');
							if (clen && !in.read(data.data(), clen)) return std::nullopt;
							return data;
						}
						in.seekg(clen, std::ios::cur);
					}
					return std::nullopt;
				}
				in.seekg(pluginStart + static_cast<std::streamoff>(length));
				if (!in) return std::nullopt;
			}
			return std::nullopt;
		}
	}

	void FormJournal::PrepareForLoad(std::string_view a_saveName, std::uint32_t a_pluginUid, bool a_create)
	{
		const auto       t0 = std::chrono::steady_clock::now();
		std::scoped_lock lk(mutex_);
		Revert();  // now, not only in SKSE's callback: the templates below must be in their own state
		preloadedIds_.clear();
		if (!a_create && made_.empty()) return;

		nlohmann::json ops = nlohmann::json::array();
		if (const auto path = CosavePathFor(a_saveName)) {
			std::uint32_t len = 0;
			const auto    record = ReadCosaveRecord(*path, a_pluginUid, kRecordType, kVersion);
			if (record && record->size() >= sizeof(len)) {
				std::memcpy(&len, record->data(), sizeof(len));
				try {
					if (len <= record->size() - sizeof(len)) ops = nlohmann::json::parse(record->substr(sizeof(len), len)).value("ops", ops);
				} catch (const std::exception& e) {
					logger::warn("[FormJournal] The journal of '{}' cannot be read: {}", Core::Paths::PathToUtf8(*path), e.what());
				}
			}
		}

		std::size_t created = 0, reused = 0, moved = 0, skipped = 0;
		std::unordered_map<std::string, RE::FormID> early;  // clone key -> id, for clone-of-clone templates
		for (const auto& op : ops) {
			if (op.value("op", "") != "clone" || !op.contains("form_id")) continue;
			const auto key = op.value("key", "");
			const auto want = op.value("form_id", RE::FormID{ 0 });
			const auto tmplKey = op.value("template", "");
			RE::TESForm* tmpl = nullptr;
			if (tmplKey.starts_with("clone:")) {
				if (const auto it = early.find(tmplKey); it != early.end()) tmpl = RE::TESForm::LookupByID(it->second);
			} else {
				tmpl = ObjectHandle::ResolveStableFormKeyOnGameThread(tmplKey);
			}
			if (!SaveRules::IsDynamicId(want) || preloadedIds_.contains(want)) {
				++skipped;
				continue;
			}
			auto*      there = RE::TESForm::LookupByID(want);
			const auto poolKey = std::format("{}|{}", tmpl ? tmpl->GetFormID() : 0, key);
			const auto step = SaveRules::DecideClone(there, IsOurs(there), there && tmpl && there->GetFormType() == tmpl->GetFormType());
			if (step == SaveRules::CloneStep::kReplace) {
				if (!MoveClone(want, 0)) {
					++skipped;
					continue;
				}
				++moved;
				there = nullptr;
			}
			if (step == SaveRules::CloneStep::kBlocked) {
				logger::warn("[FormJournal] FormID {:08X} of clone '{}' is taken by another form (type {}); the clone gets a new id, and what lies in bags is lost.",
					want, key, static_cast<int>(there->GetFormType()));
			}
			if (key.empty() || !tmpl || step == SaveRules::CloneStep::kBlocked) {
				++skipped;
				continue;
			}

			const auto pooled = clonePool_.find(poolKey);
			const bool same = there && pooled != clonePool_.end() && pooled->second == want;
			if (there) {
				if (!same && there != tmpl) {
					there->Copy(tmpl);
					FixupClonedForm(there, tmpl);
				}
				++reused;
			} else if (a_create) {
				there = tmpl->CreateDuplicateForm(false, nullptr);
				if (!there) {
					++skipped;
					continue;
				}
				MoveToCloneRange(there, want);
				made_[there->GetFormID()] = there;
				if (there->GetFormID() != want || RE::TESForm::LookupByID(want) != there) {
					logger::warn("[FormJournal] could not assign FormID {:08X} to clone '{}'.", want, key);
					++skipped;
					continue;
				}
				FixupClonedForm(there, tmpl);
				++created;
			} else {
				continue;  // made after the load, as without persistent_clones after a restart
			}
			Pool(poolKey, want);
			preloadedIds_.insert(want);
			early[key] = want;
		}

		// Ids below the reserved block belong to the game: nothing of ours may wait there for another save.
		std::vector<RE::FormID> low;
		for (const auto& [id, form] : made_) {
			if (id < kCloneIdFirst && !preloadedIds_.contains(id)) low.push_back(id);
		}
		for (const auto id : low) moved += MoveClone(id, 0);
		if (created || reused || moved || skipped) {
			logger::info("[FormJournal] Clones before the load: {} made, {} reused, {} of other saves moved away, {} skipped ({:.2f} ms).",
				created, reused, moved, skipped, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
		}
	}

	// While it loads a save over another one, the game gives our clones of armor new ids, and the save
	// no longer finds them in the bags. Seen in the game; weapons and food keep theirs.
	struct KeepIdHook
	{
		static void thunk(RE::TESObjectARMO* a_this, RE::FormID a_id, bool a_updateFile)
		{
			if (!t_moving && a_this && SaveRules::IsDynamicId(a_this->GetFormID())) {
				auto*            journal = FormJournal::GetSingleton();
				std::scoped_lock lk(journal->mutex_);
				if (journal->IsOurs(a_this)) {
					logger::info("[FormJournal] clone {:08X} keeps its id; the game wanted {:08X}", a_this->GetFormID(), a_id);
					return;
				}
			}
			func(a_this, a_id, a_updateFile);
		}
		static inline REL::Relocation<decltype(thunk)> func;
	};

	void FormJournal::Install()
	{
		REL::Relocation<std::uintptr_t> table{ RE::VTABLE_TESObjectARMO[0] };
		KeepIdHook::func = table.write_vfunc(0x38, KeepIdHook::thunk);
	}

	void FormJournal::ReplayPending()
	{
		nlohmann::json mapping = nlohmann::json::object();
		std::size_t    applied = 0, failed = 0;
		{
			std::scoped_lock lk(mutex_);
			auto pending = std::move(pendingReplay_);
			pendingReplay_.clear();
			struct ClearPreloaded
			{
				std::unordered_set<RE::FormID>& ids;
				~ClearPreloaded() { ids.clear(); }
			} clearPreloaded{ preloadedIds_ };
			for (auto& op : pending) {
				if (auto* form = Apply(op, true); form) {
					if (op.value("op", "") == "clone") mapping[op.value("key", "")] = form->GetFormID();
					ops_.push_back(std::move(op));
					++applied;
				} else {
					++failed;
				}
			}
		}
		if (applied || failed) {
			logger::info("[FormJournal] Replayed {} form op(s), {} failed (missing plugin / form).", applied, failed);
			if (failed) {
				Core::Diagnostics::GetSingleton()->Record("warn", "FormJournal",
					std::format("{} journaled form op(s) could not be re-applied (form or plugin missing).", failed));
			}
			EventBridge::GetSingleton()->EmitSyntheticEvent("forms_restored", "spf",
				nlohmann::json{ { "applied", applied }, { "failed", failed }, { "clones", std::move(mapping) } });
		}
	}

	void FormJournal::DiscardPending()
	{
		std::scoped_lock lk(mutex_);
		pendingReplay_.clear();
		preloadedIds_.clear();
	}

	std::string FormJournal::JournalJson() const
	{
		std::scoped_lock lk(mutex_);
		nlohmann::json clones = nlohmann::json::object();
		for (const auto& [k, id] : clones_) clones[k] = id;
		return nlohmann::json{ { "ops", ops_ }, { "clones", clones }, { "originals", originals_.size() } }.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
	}

	std::size_t FormJournal::Size() const
	{
		std::scoped_lock lk(mutex_);
		return ops_.size();
	}
}
