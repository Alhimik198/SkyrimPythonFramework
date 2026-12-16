#pragma once

namespace SPF::Engine
{
	// Watches the projectile manager once per frame on the game thread while a script
	// subscribes to "projectile_impact" / "projectile_expired", and emits:
	//   projectile_impact  - the frame a projectile registers its first impact
	//   projectile_expired - a projectile vanished without ever registering an impact
	// Both carry the position on the previous frame, so a script can test the last
	// flown leg (prev_pos -> pos) for objects without collision (grass, tree crowns).
	class ProjectileWatcher
	{
	public:
		static ProjectileWatcher* GetSingleton();

		// Called by EventBridge when the subscription mask changes.
		void SetEnabled(bool a_enabled);

		// Called once per frame from the frame hooks (any thread): queues one game-thread tick.
		void OnFrame();

		// Hooks Projectile::AddImpact (vfunc 0xBD) on every projectile class, so the impact
		// is reported even when the projectile is deleted in the same frame (spell missiles).
		void InstallImpactHooks();
		void OnImpact(RE::Projectile* a_proj, RE::TESObjectREFR* a_ref, const RE::NiPoint3& a_loc);

	private:
		ProjectileWatcher() = default;

		struct Tracked
		{
			RE::FormID   refId{ 0 };
			RE::FormID   baseId{ 0 };
			RE::FormID   shooterId{ 0 };
			const char*  kind{ "other" };
			RE::NiPoint3 origin;
			RE::NiPoint3 prevPos;
			RE::NiPoint3 pos;
			RE::NiPoint3 velocity;
			float        livingTime{ 0.0f };
			bool         impacted{ false };
			std::uint64_t frame{ 0 };
		};

		void Schedule();
		void Tick();

		std::atomic<bool> enabled_{ false };
		std::atomic<bool> scheduled_{ false };
		std::uint64_t     frame_{ 0 };
		std::uint64_t     sessionGen_{ 0 };
		std::mutex        trackedLock_;  // AddImpact may run off the main thread
		std::unordered_map<const RE::Projectile*, Tracked> tracked_;
	};
}
