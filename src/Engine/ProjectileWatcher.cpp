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
				self->tracked_.clear();
				return;
			}
			self->Tick();
		});
	}

	void ProjectileWatcher::Tick()
	{
		auto* session = Core::SessionManager::GetSingleton();
		const auto gen = session->Generation();
		if (gen != sessionGen_) {
			sessionGen_ = gen;
			tracked_.clear();  // pointers from another session are stale
		}
		if (!session->IsInGame()) {
			tracked_.clear();
			return;
		}
		auto* mgr = RE::Projectile::Manager::GetSingleton();
		if (!mgr) {
			return;
		}
		const auto frame = ++frame_;
		auto* bridge = EventBridge::GetSingleton();

		{
			RE::BSSpinLockGuard lk(mgr->projectileLock);
			auto visit = [&](const RE::BSTArray<RE::ProjectileHandle>& a_list) {
				for (const auto& handle : a_list) {
					const auto proj = handle.get();
					if (!proj || proj->IsDeleted()) {
						continue;
					}
					auto& rt = proj->GetProjectileRuntimeData();
					const auto pos = proj->GetPosition();
					auto [it, isNew] = tracked_.try_emplace(proj.get());
					auto& t = it->second;
					if (isNew || t.refId != proj->GetFormID()) {
						t = Tracked{};
						t.refId = proj->GetFormID();
						if (const auto* base = proj->GetBaseObject()) {
							t.baseId = base->GetFormID();
						}
						const auto shooter = rt.shooter.get();
						t.shooterId = shooter ? shooter->GetFormID() : 0;
						t.kind = KindOf(proj.get());
						t.origin = pos;
						t.prevPos = pos;
					} else {
						t.prevPos = t.pos;
					}
					t.pos = pos;
					t.velocity = rt.linearVelocity;
					t.livingTime = rt.livingTime;
					t.frame = frame;

					if (t.impacted) {
						continue;
					}
					for (const auto* impact : rt.impacts) {
						if (!impact) {
							continue;
						}
						t.impacted = true;
						auto payload = BasePayload(t);
						payload["impact_pos"] = Vec(impact->desiredTargetLoc);
						const auto hit = impact->collidee.get();
						payload["impact_ref_id"] = hit ? hit->GetFormID() : 0;
						bridge->PushEvent(EventSnapshot{ "projectile_impact", "native", 0, 0, std::move(payload) });
						break;
					}
				}
			};
			visit(mgr->unlimited);
			visit(mgr->limited);
			visit(mgr->pending);
		}

		for (auto it = tracked_.begin(); it != tracked_.end();) {
			if (it->second.frame == frame) {
				++it;
				continue;
			}
			if (!it->second.impacted) {
				bridge->PushEvent(EventSnapshot{ "projectile_expired", "native", 0, 0, BasePayload(it->second) });
			}
			it = tracked_.erase(it);
		}
	}
}
