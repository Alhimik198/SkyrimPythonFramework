#include "Engine/StolenItems.h"

#include "Engine/GameThreadDispatcher.h"
#include "Engine/ObjectHandle.h"

#include <set>

namespace SPF::Engine::StolenItems
{
	namespace
	{
		constexpr int kMostStacks = 512;  // moved at once

		struct Stack
		{
			RE::TESBoundObject* object{ nullptr };
			RE::ExtraDataList*  extra{ nullptr };
			Item                item;
		};

		bool IsWorn(const RE::ExtraDataList* a_extra)
		{
			return a_extra->HasType(RE::ExtraDataType::kWorn) || a_extra->HasType(RE::ExtraDataType::kWornLeft);
		}

		/// Visits stacks that have a strange owner until the visitor returns true.
		template <class F>
		void Each(RE::TESObjectREFR* a_holder, F&& a_visit)
		{
			const auto* self = a_holder->GetBaseObject();
			for (const auto& [object, data] : a_holder->GetInventory()) {
				const auto& entry = data.second;
				if (!object || data.first <= 0 || !entry || !entry->extraLists || entry->IsQuestObject()) continue;
				for (auto* extra : *entry->extraLists) {
					const auto* owner = extra ? extra->GetOwner() : nullptr;
					if (!owner || owner == self) continue;
					Stack stack{ object, extra, {} };
					stack.item.formId = object->GetFormID();
					const char* name = entry->GetDisplayName();
					stack.item.name = name ? name : "";
					stack.item.count = std::clamp(extra->GetCount(), 1, data.first);
					stack.item.worn = IsWorn(extra);
					stack.item.value = object->GetGoldValue();
					stack.item.ownerId = owner->GetFormID();
					if (a_visit(stack)) return;
				}
			}
		}
	}

	std::optional<std::vector<Item>> Get(RE::FormID a_holder)
	{
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<std::vector<Item>>("GetStolenItems", [a_holder]() {
			std::vector<Item> out;
			if (auto* holder = ObjectHandle::ResolveRefrByIdOnGameThread(a_holder); holder) {
				Each(holder, [&](Stack& a_stack) {
					out.push_back(std::move(a_stack.item));
					return false;
				});
			}
			return out;
		});
	}

	std::optional<std::vector<Item>> GiveBack(RE::FormID a_holder, RE::FormID a_owner, RE::FormID a_to)
	{
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<std::vector<Item>>("GiveBackStolenItems", [=]() {
			std::vector<Item> out;
			auto*             holder = ObjectHandle::ResolveActorByIdOnGameThread(a_holder);
			auto*             to = ObjectHandle::ResolveRefrByIdOnGameThread(a_to);
			auto*             equip = RE::ActorEquipManager::GetSingleton();
			if (!holder || holder->IsDead() || !to || holder == to || !equip) return out;

			std::set<std::pair<RE::FormID, bool>> takenOff;  // form, in the left hand
			std::set<RE::FormID>                  wasWorn;
			std::set<const RE::ExtraDataList*>    moved;
			for (int i = 0; i < kMostStacks; ++i) {
				// Anew each time: taking off and moving change the lists
				Stack found;
				Each(holder, [&](Stack& a_stack) {
					if (a_stack.item.ownerId != a_owner || moved.contains(a_stack.extra)) return false;
					found = a_stack;
					return true;
				});
				if (!found.object) break;
				const bool left = found.extra->HasType(RE::ExtraDataType::kWornLeft);
				if (found.item.worn && takenOff.emplace(found.item.formId, left).second) {
					wasWorn.insert(found.item.formId);
					found.extra->RemoveByType(RE::ExtraDataType::kCannotWear);  // else it cannot be taken off
					equip->UnequipObject(holder, found.object, found.extra, found.item.count, nullptr, false, true, false, true);
					continue;
				}
				moved.insert(found.extra);
				holder->RemoveItem(found.object, found.item.count, RE::ITEM_REMOVE_REASON::kStoreInContainer, found.extra, to);
				found.item.worn = wasWorn.erase(found.item.formId) > 0;
				out.push_back(std::move(found.item));
			}
			return out;
		});
	}
}
