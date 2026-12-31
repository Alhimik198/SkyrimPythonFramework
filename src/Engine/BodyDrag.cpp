#include "Engine/BodyDrag.h"

#include "Engine/ArmReach.h"
#include "Engine/EventBridge.h"
#include "Engine/GameThreadDispatcher.h"
#include "Engine/ObjectHandle.h"

#include <RE/H/hkpRigidBody.h>

#include <mutex>
#include <unordered_map>

namespace SPF::Engine::BodyDrag
{
	namespace
	{
		constexpr float kReach = 170.0f;      // units: no farther may the limb be at the start
		constexpr float kLost = 450.0f;
		constexpr float kBehind = 28.0f, kBeside = 20.0f, kHeight = 70.0f;  // the hand of a walking person
		constexpr float kPull = 11.0f;        // per second: how fast the gap closes
		constexpr float kFastest = 380.0f;    // units per second
		constexpr float kMostWeight = 28.0f;
		constexpr float kTurning = 3.5f;      // radians per second
		constexpr float kRise = 0.7f;         // seconds until the limb is up
		constexpr float kStuckGap = 60.0f, kFreeGap = 22.0f;
		constexpr float kStuckAfter = 0.6f, kPassAtLeast = 0.5f, kPassAtMost = 4.0f;

		constexpr const char* kLimbs[]{ "NPC R Hand [RHnd]", "NPC L Hand [LHnd]", "NPC R Foot [Rft ]", "NPC L Foot [Lft ]" };

		struct Part
		{
			RE::NiPointer<RE::NiAVObject> node;
			RE::COL_LAYER                 layer;
		};

		struct Drag
		{
			RE::FormID        body{ 0 };
			State             state;
			bool              arm{ false };
			RE::NiPoint3      last{};    // the actor in the frame before
			RE::NiPoint3      pace{};    // and its velocity, evened out
			RE::NiPoint3      weight{};  // how far the body hangs behind, made up for
			float             yaw{ 0.0f };
			float             held{ 0.0f }, passing{ 0.0f };
			std::vector<Part> parts;     // as they were, while the body goes through things
			std::uintptr_t    root{ 0 };
		};

		std::mutex                                     g_lock;
		std::unordered_map<RE::FormID, Drag>           g_drags;
		std::atomic<bool>                              g_any{ false };
		std::chrono::steady_clock::time_point          g_frame{};

		RE::bhkRigidBody* BodyOf(const RE::NiAVObject* a_node)
		{
			auto* object = a_node ? a_node->collisionObject.get() : nullptr;
			auto* shaped = object ? object->AsBhkNiCollisionObject() : nullptr;
			auto* body = shaped && shaped->body ? netimmerse_cast<RE::bhkRigidBody*>(shaped->body.get()) : nullptr;
			auto* havok = body ? static_cast<RE::hkpRigidBody*>(body->referencedObject.get()) : nullptr;
			return havok && havok->world ? body : nullptr;
		}

		RE::NiPoint3 PlaceOf(const RE::bhkRigidBody* a_body, float a_unit)
		{
			float v[4];
			_mm_storeu_ps(v, static_cast<const RE::hkpRigidBody*>(a_body->referencedObject.get())->motion.motionState.transform.translation.quad);
			return RE::NiPoint3{ v[0], v[1], v[2] } / a_unit;
		}

		RE::NiPoint3 PaceOf(const RE::bhkRigidBody* a_body, float a_unit)
		{
			float v[4];
			_mm_storeu_ps(v, static_cast<const RE::hkpRigidBody*>(a_body->referencedObject.get())->motion.linearVelocity.quad);
			return RE::NiPoint3{ v[0], v[1], v[2] } / a_unit;
		}

		void Move(RE::bhkRigidBody* a_body, const RE::NiPoint3& a_pace, float a_unit, float a_spin)
		{
			const auto& spin = static_cast<const RE::hkpRigidBody*>(a_body->referencedObject.get())->motion.angularVelocity;
			const RE::hkVector4 calmed{ _mm_mul_ps(spin.quad, _mm_set1_ps(a_spin)) };
			a_body->SetLinearVelocity(RE::hkVector4{ a_pace * a_unit });
			a_body->SetAngularVelocity(calmed);
		}

		bool Sound(const RE::NiPoint3& a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }

		/// The body stops meeting anything. Parents come first: the engine passes the layer down.
		void BeginPassing(Drag& a_drag, RE::NiAVObject* a_root)
		{
			a_drag.parts.clear();
			RE::BSVisit::TraverseScenegraphCollision(a_root, [&](RE::bhkNiCollisionObject* a_object) {
				auto* node = a_object->sceneObject;
				if (auto* body = node ? BodyOf(node) : nullptr) {
					a_drag.parts.push_back({ RE::NiPointer<RE::NiAVObject>(node),
						static_cast<RE::hkpRigidBody*>(body->referencedObject.get())->collidable.GetCollisionLayer() });
				}
				return RE::BSVisit::BSVisitControl::kContinue;
			});
			for (const auto& part : a_drag.parts) part.node->SetCollisionLayer(RE::COL_LAYER::kNonCollidable);
			a_drag.passing = 0.0f;
			a_drag.state.passing = true;
			++a_drag.state.freed;
		}

		/// `a_root` is the model of the body now: another one than then was never changed.
		void EndPassing(Drag& a_drag, const RE::NiAVObject* a_root)
		{
			if (a_root && a_drag.root == reinterpret_cast<std::uintptr_t>(a_root)) {
				for (const auto& part : a_drag.parts) part.node->SetCollisionLayer(part.layer);
			}
			a_drag.parts.clear();
			a_drag.held = 0.0f;
			a_drag.state.passing = false;
		}

		void End(Drag& a_drag, const char* a_why)
		{
			if (!a_drag.state.active) return;
			if (a_drag.state.passing) {
				const auto* body = ObjectHandle::ResolveActorByIdOnGameThread(a_drag.body);
				EndPassing(a_drag, body ? body->Get3D(false) : nullptr);
			}
			a_drag.state.active = false;
			a_drag.state.ended = a_why;
			a_drag.parts.clear();
		}

		void Step(Drag& a_drag, RE::FormID a_actorId, float a_dt)
		{
			auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
			if (!actor || actor->IsDead() || actor->IsDisabled() || actor->IsDeleted() || !actor->Get3D(false)) return End(a_drag, "actor");
			auto* body = ObjectHandle::ResolveActorByIdOnGameThread(a_drag.body);
			auto* root = body && body->IsDead() && !body->IsDisabled() && !body->IsDeleted() ? body->Get3D(false) : nullptr;
			if (!root) return End(a_drag, "body");
			// Everything is looked up anew: the model may have been taken away since the last frame.
			auto* limb = BodyOf(root->GetObjectByName(a_drag.state.limb));
			auto* cell = body->GetParentCell();
			auto* world = cell ? cell->GetbhkWorld() : nullptr;
			if (!limb || !world || actor->GetParentCell() == nullptr || reinterpret_cast<std::uintptr_t>(root) != a_drag.root) return End(a_drag, "body");

			const auto  here = actor->GetPosition();
			const float turn = actor->GetAngleZ() - a_drag.yaw;
			a_drag.yaw += std::clamp(std::atan2(std::sin(turn), std::cos(turn)), -kTurning * a_dt, kTurning * a_dt);
			auto step = (here - a_drag.last) / a_dt;
			if (step.Length() > 600.0f) step = {};  // put elsewhere, not walked
			a_drag.last = here;
			a_drag.pace += (step - a_drag.pace) * std::min(1.0f, 10.0f * a_dt);
			a_drag.state.seconds += a_dt;

			const float size = actor->GetScale();
			const RE::NiPoint3 ahead{ std::sin(a_drag.yaw), std::cos(a_drag.yaw), 0.0f }, right{ ahead.y, -ahead.x, 0.0f };
			auto goal = here - ahead * (kBehind * size) + right * (kBeside * size);
			goal.z += kHeight * size * std::min(1.0f, a_drag.state.seconds / kRise);

			const float unit = RE::bhkWorld::GetWorldScale();
			if (!(unit > 0.0f)) return End(a_drag, "body");
			const auto at = PlaceOf(limb, unit);
			const auto gap = goal - at;
			const float off = gap.Length();
			if (!Sound(at) || !Sound(goal) || !std::isfinite(off)) return End(a_drag, "body");
			a_drag.state.gap = off;
			if (off > kLost) return End(a_drag, "far");
			// The arm follows the limb, but never far from where a hand can be.
			if (a_drag.arm) ArmReach::Hold(a_actorId, actor->Get3D(false), off > 30.0f ? goal - gap * (30.0f / off) : at, 1);

			if (a_drag.state.passing) {
				a_drag.passing += a_dt;
				if ((off < kFreeGap && a_drag.passing > kPassAtLeast) || a_drag.passing > kPassAtMost) EndPassing(a_drag, root);
			} else if (a_drag.state.seconds > kRise + 0.5f) {
				a_drag.held = off > kStuckGap ? a_drag.held + a_dt : 0.0f;
				if (a_drag.held > kStuckAfter) BeginPassing(a_drag, root);
			}

			if (a_drag.state.passing || off > kStuckGap) {
				a_drag.weight = {};
			} else {
				a_drag.weight += gap * (3.0f * a_dt);
				if (const float much = a_drag.weight.Length(); much > kMostWeight) a_drag.weight = a_drag.weight * (kMostWeight / much);
			}
			auto wanted = (gap + a_drag.weight) * (kPull * std::min(1.0f, a_drag.state.seconds / kRise)) + a_drag.pace;
			if (const float fast = wanted.Length(); fast > kFastest) wanted = wanted * (kFastest / fast);

			RE::BSWriteLockGuard lock(world->worldLock);
			Move(limb, a_drag.state.passing ? wanted : wanted * 0.8f + PaceOf(limb, unit) * 0.2f, unit, 0.5f);
			if (!a_drag.state.passing) return;
			// Nothing carries the body now, not even the ground: all of it goes along at the height of the feet.
			for (const auto& part : a_drag.parts) {
				auto* other = BodyOf(part.node.get());
				if (!other || other == limb) continue;
				auto pace = wanted;
				pace.z = std::clamp((here.z + 12.0f - PlaceOf(other, unit).z) * 8.0f, -200.0f, 200.0f);
				Move(other, pace, unit, 0.3f);
			}
		}
	}

	bool Start(RE::FormID a_actorId, RE::FormID a_bodyId, std::uint32_t a_limb, bool a_arm)
	{
		if (a_limb > 2 || a_actorId == a_bodyId || a_actorId == 0x14 || a_bodyId == 0x14) return false;
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<bool>("BodyDrag", [=]() -> bool {
			auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
			auto* body = ObjectHandle::ResolveActorByIdOnGameThread(a_bodyId);
			if (!actor || !body || actor->IsDead() || !body->IsDead() || !actor->Get3D(false)) return false;
			auto*       root = body->Get3D(false);
			const float unit = RE::bhkWorld::GetWorldScale();
			if (!root || !(unit > 0.0f)) return false;

			std::scoped_lock lk(g_lock);
			for (const auto& [id, other] : g_drags) {
				if (id != a_actorId && other.state.active && other.body == a_bodyId) return false;  // one at a time
			}
			Drag  drag;
			float best = kReach;
			for (std::uint32_t i = 0; i < std::size(kLimbs); ++i) {
				if ((a_limb == 1 && i > 1) || (a_limb == 2 && i < 2)) continue;
				const auto* held = BodyOf(root->GetObjectByName(kLimbs[i]));
				if (!held) continue;
				const float off = (PlaceOf(held, unit) - actor->GetPosition()).Length();
				if (off >= best) continue;
				best = off;
				drag.state.limb = kLimbs[i];
			}
			if (drag.state.limb.empty()) return false;
			if (const auto old = g_drags.find(a_actorId); old != g_drags.end()) End(old->second, "released");
			std::erase_if(g_drags, [](const auto& a_it) { return !a_it.second.state.active; });
			drag.body = a_bodyId;
			drag.state.active = true;
			drag.arm = a_arm;
			drag.root = reinterpret_cast<std::uintptr_t>(root);
			drag.last = actor->GetPosition();
			drag.yaw = actor->GetAngleZ();
			g_drags[a_actorId] = std::move(drag);
			g_any = true;
			return true;
		}).value_or(false);
	}

	void Stop(RE::FormID a_actorId)
	{
		GameThreadDispatcher::GetSingleton()->PostMutation("BodyDragStop", [a_actorId] {
			std::scoped_lock lk(g_lock);
			if (const auto it = g_drags.find(a_actorId); it != g_drags.end()) End(it->second, "released");
		});
	}

	void Clear()
	{
		std::scoped_lock lk(g_lock);
		g_drags.clear();  // the models of the last session are gone, and their layers with them
		g_any = false;
	}

	std::optional<State> Get(RE::FormID a_actorId)
	{
		std::scoped_lock lk(g_lock);
		const auto       it = g_drags.find(a_actorId);
		return it == g_drags.end() ? std::nullopt : std::optional(it->second.state);
	}

	void OnFrame()
	{
		if (!g_any.load(std::memory_order_relaxed)) return;
		const auto  now = std::chrono::steady_clock::now();
		const float dt = std::chrono::duration<float>(now - g_frame).count();
		g_frame = now;
		if (EventBridge::GetSingleton()->IsGamePaused()) return;
		std::scoped_lock lk(g_lock);
		bool             any = false;
		for (auto& [id, drag] : g_drags) {
			if (!drag.state.active) continue;
			Step(drag, id, std::clamp(dt, 0.002f, 0.05f));
			any = any || drag.state.active;
		}
		g_any = any;
	}
}
