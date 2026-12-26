#include "Engine/PlayerView.h"

#include "Engine/GameThreadDispatcher.h"
#include "Engine/ObjectHandle.h"

#include <numbers>

namespace SPF::Engine::PlayerView
{
	namespace
	{
		constexpr auto kAway = std::chrono::milliseconds(600);

		template <class T, class F>
		std::optional<T> Ask(const char* a_tag, F&& a_fn)
		{
			return GameThreadDispatcher::GetSingleton()->RunSyncQuery<T>(a_tag, std::forward<F>(a_fn));
		}

		template <class F>
		bool Try(const char* a_tag, F&& a_fn)
		{
			return Ask<bool>(a_tag, std::forward<F>(a_fn)).value_or(false);
		}

		struct Glide  // touched on the main thread only
		{
			bool                                  on{ false };
			float                                 yaw{ 0.0f }, pitch{ 0.0f }, time{ 0.0f };
			float                                 yawSpeed{ 0.0f }, pitchSpeed{ 0.0f };
			std::chrono::steady_clock::time_point last, began;
		} g_glide;

		struct Kept  // touched on the main thread only
		{
			RE::ObjectRefHandle                   ref;
			float                                 time{ 0.1f };
			std::chrono::steady_clock::time_point until, away;  // away: somebody else turns the view
		} g_kept;
		std::atomic<RE::FormID> g_keptId{ 0 };

		void LetGo()
		{
			g_kept = {};
			g_keptId.store(0, std::memory_order_relaxed);
		}

		/// The part of a reference a person looks at.
		std::optional<RE::NiPoint3> FaceOf(const RE::TESObjectREFR* a_ref)
		{
			auto* root = a_ref ? a_ref->Get3D() : nullptr;
			if (!root) return std::nullopt;
			static const RE::BSFixedString head("NPC Head [Head]");
			if (a_ref->Is(RE::FormType::ActorCharacter)) {
				if (const auto* node = root->GetObjectByName(head); node) return node->world.translate;
			}
			return root->worldBound.radius > 0.0f ? root->worldBound.center : root->world.translate;
		}

		void Aim(std::chrono::steady_clock::time_point a_now, float a_yaw, float a_pitch, float a_time)
		{
			if (!g_glide.on) {
				g_glide = {};
				g_glide.on = true;
				g_glide.last = a_now;
			}
			g_glide.began = a_now;
			g_glide.yaw = a_yaw;
			g_glide.pitch = std::clamp(a_pitch, -1.5f, 1.5f);
			g_glide.time = std::clamp(a_time, 0.02f, 2.0f);
		}

		void FollowKept(std::chrono::steady_clock::time_point a_now)
		{
			if (g_keptId.load(std::memory_order_relaxed) == 0 || a_now < g_kept.away) return;
			const auto  ref = g_kept.ref.get();
			const auto  goal = FaceOf(ref.get());
			const auto* camera = RE::PlayerCamera::GetSingleton();
			if (!goal || a_now > g_kept.until || !camera || !camera->cameraRoot) {
				LetGo();
				return;
			}
			const auto way = *goal - camera->cameraRoot->world.translate;
			Aim(a_now, std::atan2(way.x, way.y), -std::atan2(way.z, std::hypot(way.x, way.y)), g_kept.time);
		}

		bool Turn(float a_yaw, float a_pitch)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			auto* camera = RE::PlayerCamera::GetSingleton();
			if (!player || !player->Is3DLoaded()) return false;
			player->SetHeading(a_yaw);
			player->SetLooking(std::clamp(a_pitch, -1.5f, 1.5f));
			// With the weapon put away the camera turns around the player on its own.
			if (camera && camera->currentState && camera->currentState->id == RE::CameraState::kThirdPerson) {
				static_cast<RE::ThirdPersonState*>(camera->currentState.get())->freeRotation = {};
			}
			return true;
		}

		/// The part of the way left after a_dt for a critically damped spring; it starts and stops softly.
		float Ease(float a_left, float& a_speed, float a_time, float a_dt)
		{
			const float w = 2.0f / a_time;
			const float decay = std::exp(-w * a_dt);
			const float drift = (a_speed + w * a_left) * a_dt;
			const float left = (a_left + drift) * decay;
			a_speed = (a_speed - w * drift) * decay;
			return left;
		}
	}

	bool Look(float a_yaw, float a_pitch, float a_glide)
	{
		if (!std::isfinite(a_yaw) || !std::isfinite(a_pitch) || !std::isfinite(a_glide)) return false;
		return Try("PlayerLook", [=]() {
			g_kept.away = std::chrono::steady_clock::now() + kAway;
			if (a_glide <= 0.0f) {
				g_glide.on = false;
				return Turn(a_yaw, a_pitch);
			}
			const auto* player = RE::PlayerCharacter::GetSingleton();
			if (!player || !player->Is3DLoaded()) return false;
			Aim(std::chrono::steady_clock::now(), a_yaw, a_pitch, a_glide);
			return true;
		});
	}

	bool Hold(RE::FormID a_ref, float a_glide, float a_seconds)
	{
		if (!std::isfinite(a_glide) || !std::isfinite(a_seconds)) return false;
		return Try("PlayerHoldLook", [=]() {
			LetGo();
			if (a_ref == 0) return true;
			auto* ref = ObjectHandle::ResolveRefrByIdOnGameThread(a_ref);
			if (!ref || ref->IsPlayerRef() || !FaceOf(ref)) return false;
			const float seconds = a_seconds > 0.0f ? std::min(a_seconds, 600.0f) : 600.0f;
			g_kept.ref = ref->GetHandle();
			g_kept.time = a_glide;
			g_kept.until = std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<int>(seconds * 1000.0f));
			g_keptId.store(a_ref, std::memory_order_relaxed);
			return true;
		});
	}

	void LetGoAll()
	{
		LetGo();
		g_glide = {};
	}

	RE::FormID Held() { return g_keptId.load(std::memory_order_relaxed); }

	void OnFrame()
	{
		const auto now = std::chrono::steady_clock::now();
		FollowKept(now);
		if (!g_glide.on) return;
		const float dt = std::min(std::chrono::duration<float>(now - g_glide.last).count(), 0.1f);
		g_glide.last = now;
		const auto* player = RE::PlayerCharacter::GetSingleton();
		auto*       ui = RE::UI::GetSingleton();
		if (!player || !player->Is3DLoaded() || now - g_glide.began > std::chrono::seconds(8)) {
			g_glide.on = false;
			return;
		}
		if (dt <= 0.0f || ui && ui->GameIsPaused()) return;
		// How far the view still is from where it should look, the short way round.
		const float yawLeft = std::remainder(player->GetAngleZ() - g_glide.yaw, 2.0f * std::numbers::pi_v<float>);
		const float pitchLeft = player->GetAngleX() - g_glide.pitch;
		const float yaw = Ease(yawLeft, g_glide.yawSpeed, g_glide.time, dt);
		const float pitch = Ease(pitchLeft, g_glide.pitchSpeed, g_glide.time, dt);
		Turn(g_glide.yaw + yaw, g_glide.pitch + pitch);
		if (std::abs(yaw) < 0.002f && std::abs(pitch) < 0.002f && Held() == 0) g_glide.on = false;
	}

	bool SetFirstPerson(bool a_first)
	{
		return Try("PlayerView", [a_first]() {
			auto* camera = RE::PlayerCamera::GetSingleton();
			if (!camera) return false;
			if (a_first) camera->ForceFirstPerson();
			else camera->ForceThirdPerson();
			return true;
		});
	}

	namespace
	{
		RE::NiPoint3 ToPoint(const RE::hkVector4& a_vec)
		{
			alignas(16) float v[4];
			_mm_store_ps(v, a_vec.quad);
			return { v[0], v[1], v[2] };
		}

		/// Areas of the game that nobody sees or feels: triggers, sound rooms, zones.
		bool Unseen(RE::COL_LAYER a_what, RE::COL_LAYER a_layer)
		{
			using enum RE::COL_LAYER;
			switch (a_what) {
			case kTrigger:
			case kPortal:
			case kAcousticSpace:
			case kActorZone:
			case kProjectileZone:
				return true;
			case kInvisibleWall:
				return a_layer != kCharController;  // stops a walking body only
			default:
				return false;
			}
		}

		Hit Cast(RE::bhkWorld* a_world, RE::PlayerCharacter* a_player, const Ray& a_ray, RE::COL_LAYER a_layer)
		{
			const float scale = RE::bhkWorld::GetWorldScale();
			const auto  way = a_ray.to - a_ray.from;
			const float length = way.Length();
			Hit         out;
			out.pos = a_ray.to;
			out.distance = length;
			if (length < 0.01f) return out;
			RE::CFilter own{};
			a_player->GetCollisionFilterInfo(own);  // things of one group do not meet: the ray passes the player
			float passed = 0.0f;
			for (int tries = 0; passed < length; ++tries) {  // again from behind what does not count
				const auto      from = a_ray.from + way * (passed / length);
				RE::bhkPickData pick;
				pick.rayInput.from = RE::hkVector4(from * scale);
				pick.rayInput.to = RE::hkVector4(a_ray.to * scale);
				pick.rayInput.filterInfo.SetSystemGroup(own.GetSystemGroup());
				pick.rayInput.filterInfo.SetCollisionLayer(a_layer);
				a_world->PickObject(pick);
				if (!pick.rayOutput.HasHit()) return out;
				const float at = passed + (length - passed) * pick.rayOutput.hitFraction;
				const auto* ref = RE::TESHavokUtilities::FindCollidableRef(*pick.rayOutput.rootCollidable);
				const auto  layer = pick.rayOutput.rootCollidable->GetCollisionLayer();
				if (tries < 12 && (ref == a_player || Unseen(layer, a_layer))) {  // then rather a doubtful hit than a false "free"
					passed = at + 5.0f;
					continue;
				}
				out.hit = true;
				out.distance = at;
				out.pos = a_ray.from + way * (at / length);
				out.normal = ToPoint(pick.rayOutput.normal);
				out.refId = ref ? ref->GetFormID() : 0;
				out.layer = static_cast<int>(layer);
				return out;
			}
			return out;
		}

		RE::bhkWorld* World(RE::PlayerCharacter* a_player)
		{
			const auto* cell = a_player && a_player->Is3DLoaded() ? a_player->GetParentCell() : nullptr;
			return cell ? cell->GetbhkWorld() : nullptr;
		}
	}

	std::optional<std::vector<Hit>> CastRays(std::vector<Ray> a_rays, int a_layer)
	{
		if (a_layer < 0 || a_layer >= static_cast<int>(RE::COL_LAYER::kInvalid)) return std::nullopt;
		auto res = Ask<std::optional<std::vector<Hit>>>("PlayerCastRays", [rays = std::move(a_rays), a_layer]() -> std::optional<std::vector<Hit>> {
			auto*       player = RE::PlayerCharacter::GetSingleton();
			auto*       world = World(player);
			if (!world) return std::nullopt;
			std::vector<Hit>    out;
			RE::BSReadLockGuard lock(world->worldLock);
			for (const auto& ray : rays) out.push_back(Cast(world, player, ray, static_cast<RE::COL_LAYER>(a_layer)));
			return out;
		});
		return res ? std::move(*res) : std::nullopt;
	}

	std::optional<std::vector<Mark>> GetMarks(std::vector<RE::FormID> a_refs)
	{
		auto res = Ask<std::optional<std::vector<Mark>>>("PlayerMarks", [refs = std::move(a_refs)]() -> std::optional<std::vector<Mark>> {
			auto*       player = RE::PlayerCharacter::GetSingleton();
			auto*       world = World(player);
			auto*       camera = RE::Main::WorldRootCamera();
			if (!world || !camera) return std::nullopt;
			const auto          eye = camera->world.translate;
			std::vector<Mark>   out;
			RE::BSReadLockGuard lock(world->worldLock);
			for (const auto id : refs) {
				const auto* ref = ObjectHandle::ResolveRefrByIdOnGameThread(id);
				const auto  face = FaceOf(ref);
				if (!face) continue;
				Mark  mark;
				float x = 0.0f, y = 0.0f, z = 0.0f;
				mark.refId = id;
				mark.pos = *face;
				mark.distance = eye.GetDistance(*face);
				const bool ahead = camera->WorldPtToScreenPt3(*face, x, y, z, 1e-5f) && z > 0.0f;
				mark.x = x;
				mark.y = 1.0f - y;  // the engine counts from the bottom
				mark.onScreen = ahead && x >= 0.0f && x <= 1.0f && y >= 0.0f && y <= 1.0f;
				if (mark.onScreen) {
					const auto hit = Cast(world, player, { eye, *face }, RE::COL_LAYER::kLOS);
					// What it lies on or in may be a little before its middle.
					mark.visible = !hit.hit || hit.refId == id || hit.distance > mark.distance - 12.0f;
					mark.behind = mark.visible ? 0 : hit.refId;
				}
				out.push_back(mark);
			}
			return out;
		});
		return res ? std::move(*res) : std::nullopt;
	}
}
