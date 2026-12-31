#include "Engine/ArmReach.h"

#include "Engine/ArmIk.h"
#include "Engine/GameThreadDispatcher.h"
#include "Engine/ObjectHandle.h"

#include <mutex>
#include <unordered_map>

namespace SPF::Engine::ArmReach
{
	namespace
	{
		using namespace ArmIk;

		constexpr std::uint64_t kOut = 550, kHold = 350, kBack = 600;  // milliseconds
		constexpr std::uint64_t kKeep = 4000;                         // afterwards the result can be asked for
		constexpr std::uint64_t kSilence = 250;                       // Hold() was not repeated: the arm goes back

		struct Bone
		{
			const char*   name{ nullptr };
			RE::NiMatrix3 own{};     // as the animation left it
			RE::NiMatrix3 turned{};  // as we did
			bool          touched{ false };
		};

		struct Item
		{
			std::uint64_t began{ 0 };
			std::uint64_t held{ 0 };  // the last Hold(), 0 for a gesture
			Vec           to;
			std::uint32_t hand{ 0 }, where{ 0 };
			std::uintptr_t root{ 0 };
			Bone          bones[3];
			State         state;
		};

		std::mutex                           g_lock;
		std::unordered_map<RE::FormID, Item> g_items;
		std::atomic<std::uint64_t>           g_until{ 0 };  // the last arm is back then: no hook works after it
		thread_local bool                    t_turning = false;  // placing the bones comes back into the hooks

		struct Turning
		{
			Turning() noexcept { t_turning = true; }
			~Turning() noexcept { t_turning = false; }
		};

		bool Idle() noexcept
		{
			const auto until = g_until.load(std::memory_order_relaxed);
			return until == 0 || t_turning || ::GetTickCount64() > until;
		}

		bool IsSound(const Turn& a)
		{
			for (const auto& row : a.m) {
				for (const float v : row) {
					if (!std::isfinite(v) || std::abs(v) > 1.01f) return false;
				}
			}
			return true;
		}

		Vec  From(const RE::NiPoint3& a) { return { a.x, a.y, a.z }; }
		Turn From(const RE::NiMatrix3& a)
		{
			Turn out;
			for (int r = 0; r < 3; ++r) {
				for (int c = 0; c < 3; ++c) out.m[r][c] = a.entry[r][c];
			}
			return out;
		}
		RE::NiMatrix3 To(const Turn& a)
		{
			RE::NiMatrix3 out;
			for (int r = 0; r < 3; ++r) {
				for (int c = 0; c < 3; ++c) out.entry[r][c] = a.m[r][c];
			}
			return out;
		}

		struct Place
		{
			Turn  turn;
			Vec   pos;
			float scale{ 1.0f };
		};

		/// From the local transforms: those of the world may still be of the last frame.
		Place PlaceOf(const RE::NiAVObject* a_node, const RE::NiAVObject* a_root)
		{
			if (!a_node->parent || a_node == a_root) return { From(a_node->world.rotate), From(a_node->world.translate), a_node->world.scale };
			const auto over = PlaceOf(a_node->parent, a_root);
			return { over.turn * From(a_node->local.rotate),
				over.pos + over.turn * (From(a_node->local.translate) * over.scale),
				over.scale * a_node->local.scale };
		}

		float WeightAt(std::uint64_t a_age)
		{
			const auto smooth = [](float t) { return t * t * (3.0f - 2.0f * t); };
			if (a_age < kOut) return smooth(static_cast<float>(a_age) / kOut);
			if (a_age < kOut + kHold) return 1.0f;
			if (a_age < kOut + kHold + kBack) return smooth(1.0f - static_cast<float>(a_age - kOut - kHold) / kBack);
			return 0.0f;
		}

		/// How old a gesture would look the same.
		std::uint64_t AgeOf(const Item& a_item, std::uint64_t a_now)
		{
			const auto age = a_now - a_item.began;
			if (a_item.held == 0) return age;
			const auto silent = a_now - a_item.held;
			return silent < kSilence ? std::min(age, kOut) : kOut + kHold + (silent - kSilence);
		}

		void Pick(Item& a_item, RE::NiAVObject* a_root)
		{
			std::uint32_t hand = a_item.hand;
			if (hand == 0) {
				const auto away = [&](const char* a_name) {
					const auto* node = a_root->GetObjectByName(a_name);
					return node ? Length(From(node->world.translate) - a_item.to) : 1e6f;
				};
				hand = away("NPC L UpperArm [LUar]") + 4.0f < away("NPC R UpperArm [RUar]") ? 2u : 1u;
			}
			a_item.hand = hand;
			a_item.bones[0].name = "NPC Spine1 [Spn1]";
			a_item.bones[1].name = hand == 2 ? "NPC L UpperArm [LUar]" : "NPC R UpperArm [RUar]";
			a_item.bones[2].name = hand == 2 ? "NPC L Forearm [LLar]" : "NPC R Forearm [RLar]";
		}

		/// Turns the bones of one frame. Called again within the frame, it starts from the animation anew.
		void Apply(Item& a_item, RE::NiAVObject* a_root, bool a_place)
		{
			const auto  age = AgeOf(a_item, ::GetTickCount64());
			const float weight = WeightAt(age);
			a_item.state.weight = weight;
			if (weight <= 0.0f) return;
			if (!a_item.bones[0].name) Pick(a_item, a_root);

			RE::NiAVObject* nodes[3];
			for (int i = 0; i < 3; ++i) {
				auto& bone = a_item.bones[i];
				nodes[i] = a_root->GetObjectByName(bone.name);
				if (!nodes[i]) return;
				if (bone.touched && nodes[i]->local.rotate == bone.turned) nodes[i]->local.rotate = bone.own;
				bone.own = nodes[i]->local.rotate;
			}
			auto* hand = a_root->GetObjectByName(a_item.hand == 2 ? "NPC L Hand [LHnd]" : "NPC R Hand [RHnd]");
			if (!hand) return;

			const auto spine = PlaceOf(nodes[0], a_root), upper = PlaceOf(nodes[1], a_root), fore = PlaceOf(nodes[2], a_root);
			const auto tip = PlaceOf(hand, a_root);
			const auto bend = Reach({ spine.pos, upper.pos, fore.pos, tip.pos }, a_item.to, weight, a_item.held ? 0.2f : 0.65f);

			const auto over = [&](int i) { return PlaceOf(nodes[i]->parent, a_root).turn; };
			const Turn locals[3]{ over(0).Back() * bend.lean * spine.turn,
				(bend.lean * over(1)).Back() * bend.upper * bend.lean * upper.turn,
				(bend.lean * over(2)).Back() * bend.fore * bend.lean * fore.turn };
			if (!IsSound(locals[0]) || !IsSound(locals[1]) || !IsSound(locals[2])) return;
			for (int i = 0; i < 3; ++i) {
				a_item.bones[i].turned = To(locals[i]);
				a_item.bones[i].touched = true;
				nodes[i]->local.rotate = a_item.bones[i].turned;
			}
			if (a_place) {
				RE::NiUpdateData data;
				nodes[0]->Update(data);
			}
			const float off = Length(bend.pose.hand - a_item.to);
			auto&       best = a_item.state.distance;
			if (best < 0.0f || off < best) best = off;
			++a_item.state.frames;
		}

		void Visit(RE::FormID a_id, RE::NiAVObject* a_root, std::uint32_t a_where)
		{
			const Turning    turning;
			std::scoped_lock lk(g_lock);
			const auto       it = g_items.find(a_id);
			if (it == g_items.end() || !(it->second.where & a_where) || !a_root) return;
			it->second.root = reinterpret_cast<std::uintptr_t>(a_root);
			Apply(it->second, a_root, a_where != 4);
		}

		struct AnimationHook
		{
			static void thunk(RE::Character* a_this, float a_delta)
			{
				func(a_this, a_delta);
				if (!Idle()) Visit(a_this->GetFormID(), a_this->Get3D(false), 1);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		struct UpdateHook
		{
			static void thunk(RE::Character* a_this, float a_delta)
			{
				func(a_this, a_delta);
				if (!Idle()) Visit(a_this->GetFormID(), a_this->Get3D(false), 2);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		struct PlaceHook
		{
			static void thunk(RE::NiAVObject* a_this, RE::NiUpdateData& a_data, std::uint32_t a_arg)
			{
				if (!Idle()) {
					const Turning    turning;
					std::scoped_lock lk(g_lock);
					for (auto& [id, item] : g_items) {
						if ((item.where & 4) && item.root == reinterpret_cast<std::uintptr_t>(a_this)) Apply(item, a_this, false);
					}
				}
				func(a_this, a_data, a_arg);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		/// On first use only: nobody pays for it otherwise.
		void Install()
		{
			static std::once_flag once;
			std::call_once(once, [] {
				if (REL::Module::IsVR()) return;
				// The original goes into place before the slot is live: job threads may already run.
				const auto hook = [](auto& a_func, std::uintptr_t a_table, std::size_t a_slot, auto a_thunk) {
					a_func = reinterpret_cast<const std::uintptr_t*>(a_table)[a_slot];
					REL::Relocation<std::uintptr_t>{ a_table }.write_vfunc(a_slot, a_thunk);
				};
				const auto character = REL::Relocation<std::uintptr_t>{ RE::Character::VTABLE[0] }.address();
				hook(AnimationHook::func, character, 0x7D, AnimationHook::thunk);
				hook(UpdateHook::func, character, 0xAD, UpdateHook::thunk);
				hook(PlaceHook::func, REL::Relocation<std::uintptr_t>{ RE::BSFadeNode::VTABLE[0] }.address(), 0x2C, PlaceHook::thunk);
				logger::info("[ArmReach] hooks installed");
			});
		}
	}

	bool Start(RE::FormID a_actorId, float a_x, float a_y, float a_z, std::uint32_t a_hand, std::uint32_t a_where)
	{
		if (!std::isfinite(a_x) || !std::isfinite(a_y) || !std::isfinite(a_z) || a_hand > 2) return false;
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<bool>("ArmReach", [=]() -> bool {
			const auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
			auto*       root = actor && !actor->IsDead() ? actor->Get3D(false) : nullptr;
			if (!root || !root->GetObjectByName("NPC R UpperArm [RUar]")) return false;  // not a person
			Install();
			std::scoped_lock lk(g_lock);
			const auto       now = ::GetTickCount64();
			std::erase_if(g_items, [&](const auto& a_it) { return now - std::max(a_it.second.began, a_it.second.held) > kOut + kHold + kBack + kKeep; });
			Item item;
			item.began = now;
			item.to = { a_x, a_y, a_z };
			item.hand = a_hand;
			item.where = a_where;
			item.root = reinterpret_cast<std::uintptr_t>(root);
			g_items[a_actorId] = item;
			g_until = now + kOut + kHold + kBack + 100;
			return true;
		}).value_or(false);
	}

	void Hold(RE::FormID a_actorId, RE::NiAVObject* a_root, const RE::NiPoint3& a_to, std::uint32_t a_hand)
	{
		if (!a_root || !a_root->GetObjectByName("NPC R UpperArm [RUar]")) return;
		Install();
		std::scoped_lock lk(g_lock);
		const auto       now = ::GetTickCount64();
		auto&            item = g_items[a_actorId];
		const auto       root = reinterpret_cast<std::uintptr_t>(a_root);
		if (item.held == 0 || item.root != root || item.hand != a_hand || now - item.held > kSilence + kBack) {
			item = {};
			item.began = now;
			item.hand = a_hand;
			item.where = 4;
			item.root = root;
		} else if (now - item.held > kSilence) {
			item.began = now - std::min(now - item.began, kOut);  // a pause of the game: nobody has seen the arm go
		}
		item.held = now;
		item.to = { a_to.x, a_to.y, a_to.z };
		g_until = std::max(g_until.load(), now + kSilence + kBack + 100);
	}

	void Stop(RE::FormID a_actorId)
	{
		std::scoped_lock lk(g_lock);
		g_items.erase(a_actorId);
		if (g_items.empty()) g_until = 0;
	}

	void Clear()
	{
		std::scoped_lock lk(g_lock);
		g_items.clear();
		g_until = 0;
	}

	std::optional<State> Get(RE::FormID a_actorId)
	{
		std::scoped_lock lk(g_lock);
		const auto       it = g_items.find(a_actorId);
		return it == g_items.end() ? std::nullopt : std::optional(it->second.state);
	}
}
