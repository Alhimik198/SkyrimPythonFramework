#include "Engine/ProjectileWatcher.h"
#include "Core/SessionManager.h"
#include "Engine/EventBridge.h"

namespace SPF::Engine
{
	namespace
	{
		const char* KindOf(const RE::Projectile* a_proj) noexcept
		{
			switch (a_proj->GetFormType()) {
			case RE::FormType::ProjectileMissile: return "missile";
			case RE::FormType::ProjectileArrow: return "arrow";
			case RE::FormType::ProjectileGrenade: return "grenade";
			case RE::FormType::ProjectileBeam: return "beam";
			case RE::FormType::ProjectileFlame: return "flame";
			case RE::FormType::ProjectileCone: return "cone";
			case RE::FormType::ProjectileBarrier: return "barrier";
			default: return "other";
			}
		}

		nlohmann::json Vec(const RE::NiPoint3& a_p)
		{
			return nlohmann::json{ { "x", a_p.x }, { "y", a_p.y }, { "z", a_p.z } };
		}

		nlohmann::json BasePayload(const auto& a_t)
		{
			return nlohmann::json{
				{ "ref_id", a_t.refId },
				{ "base_id", a_t.baseId },
				{ "shooter_id", a_t.shooterId },
				{ "shooter_is_player", a_t.shooterId == 0x14 },
				{ "kind", a_t.kind },
				{ "origin", Vec(a_t.origin) },
				{ "prev_pos", Vec(a_t.prevPos) },
				{ "pos", Vec(a_t.pos) },
				{ "velocity", Vec(a_t.velocity) },
				{ "living_time", a_t.livingTime },
			};
		}
	}

	namespace
	{
		template <std::size_t I>
		struct AddImpactHook
		{
			static RE::Projectile::ImpactData* thunk(RE::Projectile* a_this, RE::TESObjectREFR* a_ref, const RE::NiPoint3& a_loc,
				const RE::NiPoint3& a_vel, RE::hkpCollidable* a_coll, std::int32_t a_arg6, std::uint32_t a_arg7)
			{
				auto* result = orig(a_this, a_ref, a_loc, a_vel, a_coll, a_arg6, a_arg7);
				try {
					ProjectileWatcher::GetSingleton()->OnImpact(a_this, a_ref, a_loc);
				} catch (...) {
				}
				return result;
			}
			static inline REL::Relocation<decltype(thunk)> orig;
		};

		template <std::size_t I, class T>
		void HookClass()
		{
			REL::Relocation<std::uintptr_t> vt{ T::VTABLE[0] };
			AddImpactHook<I>::orig = vt.write_vfunc(0xBD, AddImpactHook<I>::thunk);
		}
	}

	void ProjectileWatcher::InstallImpactHooks()
	{
		if (REL::Module::IsVR()) {
			logger::warn("[ProjectileWatcher] VR: AddImpact hooks skipped; impacts come from per-frame scan only.");
			return;
		}
		try {
			HookClass<0, RE::MissileProjectile>();
			HookClass<1, RE::ArrowProjectile>();
			HookClass<2, RE::GrenadeProjectile>();
			HookClass<3, RE::BeamProjectile>();
			HookClass<4, RE::FlameProjectile>();
			HookClass<5, RE::ConeProjectile>();
			HookClass<6, RE::BarrierProjectile>();
			logger::info("[ProjectileWatcher] Hooked Projectile::AddImpact (vfunc 0xBD) on 7 projectile classes.");
		} catch (const std::exception& e) {
			logger::error("[ProjectileWatcher] AddImpact hook failed: {}", e.what());
		}
	}

	void ProjectileWatcher::OnImpact(RE::Projectile* a_proj, RE::TESObjectREFR* a_ref, const RE::NiPoint3& a_loc)
	{
		if (!a_proj || !enabled_.load(std::memory_order_acquire)) {
			return;
		}
		nlohmann::json payload;
		{
			std::scoped_lock lk(trackedLock_);
			auto& t = tracked_[a_proj];
			const auto pos = a_proj->GetPosition();
			if (t.refId != a_proj->GetFormID()) {  // impact before the first frame scan saw it
				t = Tracked{};
				t.refId = a_proj->GetFormID();
				if (const auto* base = a_proj->GetBaseObject()) {
					t.baseId = base->GetFormID();
				}
				const auto shooter = a_proj->GetProjectileRuntimeData().shooter.get();
				t.shooterId = shooter ? shooter->GetFormID() : 0;
				t.kind = KindOf(a_proj);
				t.origin = pos;
				t.prevPos = pos;
				t.frame = frame_;
			}
			if (t.impacted) {
				return;  // report the first impact only
			}
			t.impacted = true;
			t.pos = pos;
			t.velocity = a_proj->GetProjectileRuntimeData().linearVelocity;
			t.livingTime = a_proj->GetProjectileRuntimeData().livingTime;
			payload = BasePayload(t);
		}
		payload["impact_pos"] = Vec(a_loc);
		payload["impact_ref_id"] = a_ref ? a_ref->GetFormID() : 0;
		EventBridge::GetSingleton()->PushEvent(EventSnapshot{ "projectile_impact", "native", 0, 0, std::move(payload) });
	}

	ProjectileWatcher* ProjectileWatcher::GetSingleton()
	{
		static ProjectileWatcher instance;
		return &instance;
	}

	void ProjectileWatcher::SetEnabled(bool a_enabled)
	{
		if (enabled_.exchange(a_enabled, std::memory_order_acq_rel) == a_enabled) {
			return;
		}
		if (a_enabled) {
			logger::info("[ProjectileWatcher] Enabled (per-frame projectile impact tracking).");
		}
	}

	void ProjectileWatcher::OnFrame()
	{
		if (enabled_.load(std::memory_order_acquire)) {
			Schedule();
		}
	}

	void ProjectileWatcher::Schedule()
	{
		if (scheduled_.exchange(true, std::memory_order_acq_rel)) {
			return;
		}
		auto* taskIfc = SKSE::GetTaskInterface();
		if (!taskIfc) {
			scheduled_.store(false, std::memory_order_release);
			return;
		}
		// Never re-add from inside the task: SKSE drains its queue until empty, so a task
		// that re-queues itself spins the main thread forever. OnFrame() (per-frame hooks)
		// queues at most one tick at a time.
		taskIfc->AddTask([]() {
			auto* self = ProjectileWatcher::GetSingleton();
			self->scheduled_.store(false, std::memory_order_release);
			if (!self->enabled_.load(std::memory_order_acquire)) {
				std::scoped_lock lk(self->trackedLock_);
				self->tracked_.clear();
				return;
			}
			self->Tick();
		});
	}

	void ProjectileWatcher::Tick()
	{
		struct Seen
		{
			const RE::Projectile* key;
			RE::FormID            refId, baseId, shooterId;
			const char*           kind;
			RE::NiPoint3          pos, velocity;
			float                 livingTime;
			bool                  hasImpact;
			RE::NiPoint3          impactPos;
			RE::FormID            impactRefId;
		};

		auto* session = Core::SessionManager::GetSingleton();
		const auto gen = session->Generation();
		const bool inGame = session->IsInGame();
		auto* mgr = RE::Projectile::Manager::GetSingleton();

		// 1) copy what we need under the engine's lock only (never hold our lock with it)
		std::vector<Seen> seen;
		if (inGame && mgr) {
			RE::BSSpinLockGuard lk(mgr->projectileLock);
			auto visit = [&](const RE::BSTArray<RE::ProjectileHandle>& a_list) {
				for (const auto& handle : a_list) {
					const auto proj = handle.get();
					if (!proj || proj->IsDeleted()) {
						continue;
					}
					auto& rt = proj->GetProjectileRuntimeData();
					Seen v{};
					v.key = proj.get();
					v.refId = proj->GetFormID();
					if (const auto* base = proj->GetBaseObject()) {
						v.baseId = base->GetFormID();
					}
					const auto shooter = rt.shooter.get();
					v.shooterId = shooter ? shooter->GetFormID() : 0;
					v.kind = KindOf(proj.get());
					v.pos = proj->GetPosition();
					v.velocity = rt.linearVelocity;
					v.livingTime = rt.livingTime;
					for (const auto* impact : rt.impacts) {
						if (impact) {
							v.hasImpact = true;
							v.impactPos = impact->desiredTargetLoc;
							const auto hit = impact->collidee.get();
							v.impactRefId = hit ? hit->GetFormID() : 0;
							break;
						}
					}
					seen.push_back(v);
				}
			};
			visit(mgr->unlimited);
			visit(mgr->limited);
			visit(mgr->pending);
		}

		// 2) update our table and build events
		std::vector<EventSnapshot> events;
		{
			std::scoped_lock tl(trackedLock_);
			if (gen != sessionGen_ || !inGame) {
				sessionGen_ = gen;
				tracked_.clear();  // pointers from another session are stale
				if (!inGame) {
					return;
				}
			}
			const auto frame = ++frame_;
			for (const auto& v : seen) {
				auto& t = tracked_[v.key];
				if (t.refId != v.refId) {
					t = Tracked{};
					t.refId = v.refId;
					t.baseId = v.baseId;
					t.shooterId = v.shooterId;
					t.kind = v.kind;
					t.origin = v.pos;
					t.prevPos = v.pos;
				} else {
					t.prevPos = t.pos;
				}
				t.pos = v.pos;
				t.velocity = v.velocity;
				t.livingTime = v.livingTime;
				t.frame = frame;
				if (!t.impacted && v.hasImpact) {  // fallback if the AddImpact hook missed it
					t.impacted = true;
					auto payload = BasePayload(t);
					payload["impact_pos"] = Vec(v.impactPos);
					payload["impact_ref_id"] = v.impactRefId;
					events.push_back(EventSnapshot{ "projectile_impact", "native", 0, 0, std::move(payload) });
				}
			}
			for (auto it = tracked_.begin(); it != tracked_.end();) {
				if (it->second.frame == frame) {
					++it;
					continue;
				}
				if (!it->second.impacted) {
					events.push_back(EventSnapshot{ "projectile_expired", "native", 0, 0, BasePayload(it->second) });
				}
				it = tracked_.erase(it);
			}
		}
		auto* bridge = EventBridge::GetSingleton();
		for (auto& ev : events) {
			bridge->PushEvent(std::move(ev));
		}
	}
}
