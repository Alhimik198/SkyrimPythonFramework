#pragma once

namespace SPF::Engine
{
	struct EventSnapshot
	{
		std::string    name;
		std::string    source;
		std::uint64_t  timestampMs{ 0 };
		std::uint64_t  sessionGen{ 0 };
		nlohmann::json payload;
		std::uint64_t  number{ 0 };  // counts all events, set by PushEvent
	};

	class EventBridge :
		public RE::BSTEventSink<RE::TESHitEvent>,
		public RE::BSTEventSink<RE::TESCombatEvent>,
		public RE::BSTEventSink<RE::TESEquipEvent>,
		public RE::BSTEventSink<RE::TESDeathEvent>,
		public RE::BSTEventSink<RE::TESContainerChangedEvent>,
		public RE::BSTEventSink<RE::TESMagicEffectApplyEvent>,
		public RE::BSTEventSink<RE::TESSpellCastEvent>,
		public RE::BSTEventSink<RE::TESCellAttachDetachEvent>,
		public RE::BSTEventSink<RE::TESActivateEvent>,
		public RE::BSTEventSink<RE::TESQuestStageEvent>,
		public RE::BSTEventSink<RE::TESLockChangedEvent>,
		public RE::BSTEventSink<RE::TESObjectLoadedEvent>,
		public RE::BSTEventSink<RE::TESFastTravelEndEvent>,
		public RE::BSTEventSink<RE::MenuOpenCloseEvent>,
		public RE::BSTEventSink<SKSE::ModCallbackEvent>,
		public RE::BSTEventSink<SKSE::ActionEvent>,
		public RE::BSTEventSink<SKSE::CrosshairRefEvent>,
		public RE::BSTEventSink<SKSE::CameraEvent>
	{
	public:
		enum NativeEventMask : std::uint64_t
		{
			kNone            = 0,
			kActorHit        = 1ull << 0,
			kCombatState     = 1ull << 1,
			kActorEquip      = 1ull << 2,
			kActorDeath      = 1ull << 3,
			kContainerChange = 1ull << 4,
			kMagicEffect     = 1ull << 5,
			kCellAttach      = 1ull << 6,
			kPreHealthDamage = 1ull << 7,
			kMenuOpenClose   = 1ull << 8,
			kModEvent        = 1ull << 9,
			kActorActivate   = 1ull << 10,
			kQuestStage      = 1ull << 11,
			kLockChanged     = 1ull << 12,
			kObjectLoaded    = 1ull << 13,
			kFastTravelEnd   = 1ull << 14,
			kActorAction     = 1ull << 15,
			kCrosshairRef    = 1ull << 16,
			kCameraState     = 1ull << 17,
			kProjectile      = 1ull << 18,
			kSpellCast       = 1ull << 19
		};

		static EventBridge* GetSingleton();

		void InstallSinks();
		void UninstallSinks();

		void SetSubscribedEvents(const std::vector<std::string>& a_eventNames);
		bool IsNativeEventSubscribed(std::uint64_t a_bit) const noexcept;
		bool IsGamePaused() const noexcept;
		void RefreshGamePausedState() noexcept;

		std::uint64_t PushEvent(EventSnapshot a_ev);  // the number of the event
		void EmitLifecycleEvent(std::string_view a_name, nlohmann::json a_payload = nlohmann::json::object());
		void EmitSyntheticEvent(std::string_view a_name, std::string_view a_source, nlohmann::json a_payload);

		/// Tells scripts that the game is being saved and waits until they are done with it, so that
		/// what they store still gets into the save. Does not wait when no script listens.
		void AnnounceSaving();

		/// Worker thread. Taking the next events means that it is done with the ones before.
		std::vector<EventSnapshot> PopBatch(std::size_t a_maxCount, std::chrono::milliseconds a_waitTimeout);
		void NotifyWake();
		void RequestStop();
		std::size_t QueueDepth() const;

		RE::BSEventNotifyControl ProcessEvent(const RE::TESHitEvent* a_event, RE::BSTEventSource<RE::TESHitEvent>*) override;
		RE::BSEventNotifyControl ProcessEvent(const RE::TESCombatEvent* a_event, RE::BSTEventSource<RE::TESCombatEvent>*) override;
		RE::BSEventNotifyControl ProcessEvent(const RE::TESEquipEvent* a_event, RE::BSTEventSource<RE::TESEquipEvent>*) override;
		RE::BSEventNotifyControl ProcessEvent(const RE::TESDeathEvent* a_event, RE::BSTEventSource<RE::TESDeathEvent>*) override;
		RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent* a_event, RE::BSTEventSource<RE::TESContainerChangedEvent>*) override;
		RE::BSEventNotifyControl ProcessEvent(const RE::TESMagicEffectApplyEvent* a_event, RE::BSTEventSource<RE::TESMagicEffectApplyEvent>*) override;
		RE::BSEventNotifyControl ProcessEvent(const RE::TESSpellCastEvent* a_event, RE::BSTEventSource<RE::TESSpellCastEvent>*) override;
		RE::BSEventNotifyControl ProcessEvent(const RE::TESCellAttachDetachEvent* a_event, RE::BSTEventSource<RE::TESCellAttachDetachEvent>*) override;
		RE::BSEventNotifyControl ProcessEvent(const RE::TESActivateEvent* a_event, RE::BSTEventSource<RE::TESActivateEvent>*) override;
		RE::BSEventNotifyControl ProcessEvent(const RE::TESQuestStageEvent* a_event, RE::BSTEventSource<RE::TESQuestStageEvent>*) override;
		RE::BSEventNotifyControl ProcessEvent(const RE::TESLockChangedEvent* a_event, RE::BSTEventSource<RE::TESLockChangedEvent>*) override;
		RE::BSEventNotifyControl ProcessEvent(const RE::TESObjectLoadedEvent* a_event, RE::BSTEventSource<RE::TESObjectLoadedEvent>*) override;
		RE::BSEventNotifyControl ProcessEvent(const RE::TESFastTravelEndEvent* a_event, RE::BSTEventSource<RE::TESFastTravelEndEvent>*) override;
		RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override;
		RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent* a_event, RE::BSTEventSource<SKSE::ModCallbackEvent>*) override;
		RE::BSEventNotifyControl ProcessEvent(const SKSE::ActionEvent* a_event, RE::BSTEventSource<SKSE::ActionEvent>*) override;
		RE::BSEventNotifyControl ProcessEvent(const SKSE::CrosshairRefEvent* a_event, RE::BSTEventSource<SKSE::CrosshairRefEvent>*) override;
		RE::BSEventNotifyControl ProcessEvent(const SKSE::CameraEvent* a_event, RE::BSTEventSource<SKSE::CameraEvent>*) override;

	private:
		EventBridge() = default;

		mutable std::mutex         mutex_;
		std::condition_variable    cv_;
		std::deque<EventSnapshot>  queue_;
		std::uint64_t              lastNumber_{ 0 };  // guarded by mutex_
		std::uint64_t              taken_{ 0 };       // worker thread only
		std::atomic<std::uint64_t> finished_{ 0 };    // the last event that scripts are done with
		std::atomic<bool>          savingWanted_{ false };
		std::atomic<std::uint64_t> activeMask_{ kNone };
		std::atomic<bool>          installed_{ false };
		std::atomic<bool>          uiSinkInstalled_{ false };
		std::atomic<bool>          modEventSinkInstalled_{ false };
		std::atomic<bool>          actionSinkInstalled_{ false };
		std::atomic<bool>          crosshairSinkInstalled_{ false };
		std::atomic<bool>          cameraSinkInstalled_{ false };
		std::atomic<bool>          gamePaused_{ false };
		std::atomic<bool>          stopRequested_{ false };
	};
}
