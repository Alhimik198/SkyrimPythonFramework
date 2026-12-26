#include "GameApiShared.h"
#include "Engine/GameThreadDispatcher.h"
#include "Engine/ObjectHandle.h"

namespace SPF::Engine
{
	using namespace Shared;

	namespace
	{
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
					item.isQuest = data.second && data.second->IsQuestObject();
					item.isFavorite = data.second && data.second->IsFavorited();
					item.value = data.second ? data.second->GetValue() : obj->GetGoldValue();
					out.push_back(std::move(item));
					if (out.size() >= clampedLimit) break;
				}
				return out;
			});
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
}
