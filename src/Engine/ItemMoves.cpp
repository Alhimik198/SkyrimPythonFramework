#include "Engine/ItemMoves.h"

#include "Engine/GameThreadDispatcher.h"
#include "Engine/ObjectHandle.h"

namespace SPF::Engine::ItemMoves
{
	namespace
	{
		constexpr int kMostStacks = 256;

		struct Stack
		{
			RE::TESBoundObject* object{ nullptr };
			RE::ExtraDataList*  extra{ nullptr };  // null: the plain ones
			std::int32_t        count{ 0 };
			bool                worn{ false };
			bool                left{ false };
		};

		bool IsSpecial(const RE::ExtraDataList* a_extra)
		{
			return a_extra->HasType(RE::ExtraDataType::kEnchantment) || a_extra->HasType(RE::ExtraDataType::kHealth) ||
			       a_extra->HasType(RE::ExtraDataType::kTextDisplayData) || a_extra->HasType(RE::ExtraDataType::kPoison) ||
			       a_extra->HasType(RE::ExtraDataType::kSoul);
		}

		/// The stack to go first, or an empty one when nothing may go.
		Stack Next(RE::TESObjectREFR* a_holder, const RE::TESBoundObject* a_item)
		{
			const auto inventory = a_holder->GetInventory([a_item](RE::TESBoundObject& a_object) { return &a_object == a_item; });
			Stack      best;
			for (const auto& [object, data] : inventory) {
				const auto& entry = data.second;
				if (!object || data.first <= 0 || (entry && entry->IsQuestObject())) continue;
				int          bestRank = -1;
				std::int32_t plain = data.first;
				if (entry && entry->extraLists) {
					for (auto* extra : *entry->extraLists) {
						if (!extra) continue;
						Stack stack{ object, extra, std::clamp(extra->GetCount(), 1, data.first) };
						stack.left = extra->HasType(RE::ExtraDataType::kWornLeft);
						stack.worn = stack.left || extra->HasType(RE::ExtraDataType::kWorn);
						plain -= stack.count;
						const int rank = (stack.worn ? 0 : 4) + (IsSpecial(extra) ? 2 : 0);
						if (rank > bestRank) {
							bestRank = rank;
							best = stack;
						}
					}
				}
				if (plain > 0 && bestRank < 5) best = Stack{ object, nullptr, plain };
			}
			return best;
		}

		/// Takes it off. The lists of the item change, so it has to be found anew.
		bool TakeOff(RE::TESObjectREFR* a_holder, const Stack& a_stack)
		{
			auto* actor = a_holder->As<RE::Actor>();
			auto* equip = RE::ActorEquipManager::GetSingleton();
			if (!actor || !equip) return false;
			if (actor->IsDead()) {  // a body wears nothing in earnest: the mark is enough
				a_stack.extra->RemoveByType(a_stack.left ? RE::ExtraDataType::kWornLeft : RE::ExtraDataType::kWorn);
				return true;
			}
			a_stack.extra->RemoveByType(RE::ExtraDataType::kCannotWear);
			equip->UnequipObject(actor, a_stack.object, a_stack.extra, a_stack.count, nullptr, false, true, false, true);
			return true;
		}
	}

	std::optional<std::int32_t> Move(RE::FormID a_from, RE::FormID a_to, RE::FormID a_item, std::int32_t a_count)
	{
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<std::int32_t>("MoveItem", [=]() -> std::int32_t {
			auto* from = ObjectHandle::ResolveRefrByIdOnGameThread(a_from);
			auto* to = ObjectHandle::ResolveRefrByIdOnGameThread(a_to);
			auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_item);
			auto* item = form ? form->As<RE::TESBoundObject>() : nullptr;
			if (!from || !to || from == to || !item || from->IsDeleted() || to->IsDeleted()) return 0;

			std::int32_t moved = 0;
			bool         changedBody = false;
			int          takenOff = 0;
			for (int i = 0; i < kMostStacks && moved < a_count; ++i) {
				const auto stack = Next(from, item);
				if (!stack.object) break;
				if (stack.worn) {
					if (++takenOff > 4 || !TakeOff(from, stack)) break;
					changedBody = true;
					continue;
				}
				const auto count = std::min(stack.count, a_count - moved);
				from->RemoveItem(stack.object, count, RE::ITEM_REMOVE_REASON::kStoreInContainer, stack.extra, to);
				moved += count;
			}
			if (changedBody) {
				if (auto* body = from->As<RE::Actor>(); body && body->IsDead() && body->Is3DLoaded()) body->Update3DModel();
			}
			return moved;
		});
	}

	std::optional<RE::FormID> Drop(RE::FormID a_actor, RE::FormID a_item, std::int32_t a_count)
	{
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<RE::FormID>("DropItem", [=]() -> RE::FormID {
			auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actor);
			auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_item);
			auto* item = form ? form->As<RE::TESBoundObject>() : nullptr;
			if (!actor || !item || a_count <= 0) return 0;
			auto stack = Next(actor, item);
			if (stack.worn && TakeOff(actor, stack)) stack = Next(actor, item);
			if (!stack.object || stack.worn) return 0;
			const auto handle = actor->DropObject(stack.object, stack.extra, std::min(stack.count, a_count));
			const auto dropped = handle.get();
			return dropped ? dropped->GetFormID() : 0;
		});
	}
}
