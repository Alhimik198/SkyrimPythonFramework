#include "Engine/FormJournal.h"

#include "Core/Diagnostics.h"
#include "Core/Paths.h"
#include "Core/StringUtils.h"
#include "Engine/EventBridge.h"
#include "Engine/GameApi.h"
#include "Engine/ObjectHandle.h"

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

		// Moves a fresh duplicate into the reserved block. Keeps the game-assigned id on failure.
		void MoveToCloneRange(RE::TESForm* a_dup, RE::FormID a_id = 0)
		{
			if (!a_dup) return;
			const auto id = a_id ? a_id : AllocateCloneId();
			if (!id) return;
			a_dup->SetFormID(id, false);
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
				auto* ownRanged = d->weaponData.rangedData;  // keep per-form allocation; never share pointers
				d->weaponData = t->weaponData;
				d->weaponData.rangedData = ownRanged;
				if (ownRanged && t->weaponData.rangedData) *ownRanged = *t->weaponData.rangedData;
				else if (!ownRanged) d->weaponData.rangedData = t->weaponData.rangedData;  // template data is never freed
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
				clonePool_[poolKey] = dup->GetFormID();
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
			Compact(a_op);
			ops_.push_back(std::move(a_op));
		}
		return form;
	}

	void FormJournal::Compact(nlohmann::json& a_op)
	{
		const auto op = a_op.value("op", "");
		if (op == "clone") return;
		const auto form = a_op.value("form", "");
		const bool kwOp = op == "kw_add" || op == "kw_remove";
		const auto kwKey = a_op.value("keyword_key", a_op.value("keyword", ""));
		const bool merge = op == "weapon" || op == "spell";  // partial updates: fold older fields in
		nlohmann::json folded = nlohmann::json::object();
		for (auto it = ops_.begin(); it != ops_.end();) {
			const auto itOp = it->value("op", "");
			const bool sameForm = it->value("form", "") == form;
			bool       superseded = false;
			if (sameForm && kwOp && (itOp == "kw_add" || itOp == "kw_remove")) {
				superseded = it->value("keyword_key", it->value("keyword", "")) == kwKey;
			} else if (sameForm && itOp == op && !kwOp) {
				superseded = true;
				if (merge) {
					for (const auto& [k, v] : it->items()) folded[k] = v;
				}
			}
			it = superseded ? ops_.erase(it) : it + 1;
		}
		if (merge && !folded.empty()) {
			// Re-insert the folded older fields so the new op (pushed after) overrides them.
			for (const auto& [k, v] : a_op.items()) folded[k] = v;
			a_op = std::move(folded);
		}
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
		if (len && a_intfc->ReadRecordData(blob.data(), len) != len) return;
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

	void FormJournal::PreloadClonesFromCosave(std::string_view a_saveName, std::uint32_t a_pluginUid)
	{
		const auto t0 = std::chrono::steady_clock::now();
		const auto path = CosavePathFor(a_saveName);
		if (!path) return;
		const auto record = ReadCosaveRecord(*path, a_pluginUid, kRecordType, kVersion);
		if (!record) {
			logger::info("[FormJournal] persistent_clones: no journal in '{}'.", Core::Paths::PathToUtf8(*path));
			return;
		}
		if (record->size() < sizeof(std::uint32_t)) return;
		std::uint32_t len = 0;
		std::memcpy(&len, record->data(), sizeof(len));
		if (len > record->size() - sizeof(len)) return;

		nlohmann::json j;
		try {
			j = nlohmann::json::parse(record->substr(sizeof(len), len));
		} catch (const std::exception& e) {
			logger::warn("[FormJournal] persistent_clones: journal parse failed: {}", e.what());
			return;
		}

		std::size_t restored = 0, reused = 0, skipped = 0;
		std::scoped_lock lk(mutex_);
		std::unordered_map<std::string, RE::FormID> early;  // clone key -> id, for clone-of-clone templates
		for (const auto& op : j.value("ops", nlohmann::json::array())) {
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
			if (key.empty() || !tmpl || (want >> 24) != 0xFF) {
				++skipped;
				continue;
			}
			const auto poolKey = std::format("{}|{}", tmpl->GetFormID(), key);
			if (auto* existing = RE::TESForm::LookupByID(want)) {
				// Ours from earlier in this session (same id, same type) is fine; anything else is not.
				bool ours = false;
				for (const auto& [pk, fid] : clonePool_) ours = ours || fid == want;
				if (ours && existing->GetFormType() == tmpl->GetFormType()) {
					clonePool_[poolKey] = want;
					preloadedIds_.insert(want);
					early[key] = want;
					++reused;
				} else {
					logger::warn("[FormJournal] persistent_clones: FormID {:08X} for '{}' is taken by another form (type {}); it will be recreated with a new id (items lost).",
						want, key, static_cast<int>(existing->GetFormType()));
					++skipped;
				}
				continue;
			}
			auto* dup = tmpl->CreateDuplicateForm(false, nullptr);
			if (!dup) {
				++skipped;
				continue;
			}
			MoveToCloneRange(dup, want);
			preloadedIds_.insert(want);
			if (dup->GetFormID() != want || RE::TESForm::LookupByID(want) != dup) {
				logger::warn("[FormJournal] persistent_clones: could not assign FormID {:08X} to '{}'.", want, key);
				++skipped;
				continue;
			}
			FixupClonedForm(dup, tmpl);
			clonePool_[poolKey] = want;
			early[key] = want;
			++restored;
		}
		logger::info("[FormJournal] persistent_clones: {} clone(s) created, {} reused, {} skipped before load ({:.2f} ms).",
			restored, reused, skipped, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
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
