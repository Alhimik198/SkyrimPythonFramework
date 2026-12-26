#include "Engine/EventBridge.h"
#include "Engine/GameThreadDispatcher.h"
#include "Runtime/PythonRuntime.h"
#include "Engine/AnimationEvents.h"
#include "Engine/MoreEvents.h"
#include "Engine/ProjectileWatcher.h"
#include "Papyrus/PapyrusEventHook.h"
#include "Core/Config.h"
#include "Core/Diagnostics.h"
#include "Core/SessionManager.h"
#include "Runtime/RuntimeTelemetry.h"

namespace SPF::Engine
{
	namespace
	{
		std::uint64_t NowEpochMs()
		{
			const auto now = std::chrono::system_clock::now().time_since_epoch();
			return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
		}

		RE::FormID SafeRefFormId(const RE::NiPointer<RE::TESObjectREFR>& a_ptr)
		{
			return a_ptr ? a_ptr->GetFormID() : 0;
		}

		// Some plugins (e.g. dMenu 1.0 "dmenu_updateSettings") send ModCallbackEvent with only the
		// first 16 bytes initialised, so `sender` may be stack garbage. Read it defensively.
		RE::FormID ReadFormIdSeh(const RE::TESForm* a_form) noexcept
		{
			__try {
				return a_form->GetFormID();
			} __except (EXCEPTION_EXECUTE_HANDLER) {
				return 0;
			}
		}

		RE::FormID SafeFormId(const RE::TESForm* a_form) noexcept
		{
			const auto addr = reinterpret_cast<std::uintptr_t>(a_form);
			if (addr < 0x10000 || (addr & 0x7u) != 0) return 0;
			const auto fid = ReadFormIdSeh(a_form);
			if (fid == 0 || RE::TESForm::LookupByID(fid) != a_form) return 0;
			return fid;
		}

		const char* ActionTypeName(SKSE::ActionEvent::Type a_type) noexcept
		{
			switch (a_type) {
			case SKSE::ActionEvent::Type::kWeaponSwing: return "weapon_swing";
			case SKSE::ActionEvent::Type::kSpellCast: return "spell_cast";
			case SKSE::ActionEvent::Type::kSpellFire: return "spell_fire";
			case SKSE::ActionEvent::Type::kVoiceCast: return "voice_cast";
			case SKSE::ActionEvent::Type::kVoiceFire: return "voice_fire";
			case SKSE::ActionEvent::Type::kBowDraw: return "bow_draw";
			case SKSE::ActionEvent::Type::kBowRelease: return "bow_release";
			case SKSE::ActionEvent::Type::kBeginDraw: return "begin_draw";
			case SKSE::ActionEvent::Type::kEndDraw: return "end_draw";
			case SKSE::ActionEvent::Type::kBeginSheathe: return "begin_sheathe";
			case SKSE::ActionEvent::Type::kEndSheathe: return "end_sheathe";
			default: return "unknown";
			}
		}
	}

	EventBridge* EventBridge::GetSingleton()
	{
		static EventBridge singleton;
		return &singleton;
	}

	void EventBridge::InstallSinks()
	{
		MoreEvents::Install();
		if (!installed_.exchange(true, std::memory_order_acq_rel)) {
			if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton(); holder) {
				holder->AddEventSink<RE::TESHitEvent>(this);
				holder->AddEventSink<RE::TESCombatEvent>(this);
				holder->AddEventSink<RE::TESEquipEvent>(this);
				holder->AddEventSink<RE::TESDeathEvent>(this);
				holder->AddEventSink<RE::TESContainerChangedEvent>(this);
				holder->AddEventSink<RE::TESMagicEffectApplyEvent>(this);
				holder->AddEventSink<RE::TESSpellCastEvent>(this);
				holder->AddEventSink<RE::TESCellAttachDetachEvent>(this);
				holder->AddEventSink<RE::TESActivateEvent>(this);
				holder->AddEventSink<RE::TESQuestStageEvent>(this);
				holder->AddEventSink<RE::TESLockChangedEvent>(this);
				holder->AddEventSink<RE::TESObjectLoadedEvent>(this);
				if (auto* ftSrc = holder->GetEventSource<RE::TESFastTravelEndEvent>(); ftSrc) {
					ftSrc->AddEventSink(this);
				}
				logger::info("[Events] Installed 13 native ScriptEventSourceHolder sinks.");
			} else {
				logger::error("[Events] ScriptEventSourceHolder unavailable.");
				installed_.store(false, std::memory_order_release);
			}
		}

		if (!uiSinkInstalled_.exchange(true, std::memory_order_acq_rel)) {
			if (auto* ui = RE::UI::GetSingleton(); ui) {
				ui->AddEventSink<RE::MenuOpenCloseEvent>(this);
				RefreshGamePausedState();
				logger::info("[Events] Installed MenuOpenCloseEvent UI sink.");
			} else {
				uiSinkInstalled_.store(false, std::memory_order_release);
				logger::warn("[Events] RE::UI singleton unavailable for MenuOpenCloseEvent.");
			}
		}

		if (!modEventSinkInstalled_.exchange(true, std::memory_order_acq_rel)) {
			if (auto* modSrc = SKSE::GetModCallbackEventSource(); modSrc) {
				modSrc->AddEventSink(static_cast<RE::BSTEventSink<SKSE::ModCallbackEvent>*>(this));
				logger::info("[Events] Installed SKSE ModCallbackEvent sink.");
			} else {
				modEventSinkInstalled_.store(false, std::memory_order_release);
				logger::warn("[Events] SKSE ModCallbackEventSource unavailable.");
			}
		}

		if (!actionSinkInstalled_.exchange(true, std::memory_order_acq_rel)) {
			if (auto* actSrc = SKSE::GetActionEventSource(); actSrc) {
				actSrc->AddEventSink(static_cast<RE::BSTEventSink<SKSE::ActionEvent>*>(this));
				logger::info("[Events] Installed SKSE ActionEvent sink.");
			} else {
				actionSinkInstalled_.store(false, std::memory_order_release);
				logger::warn("[Events] SKSE ActionEventSource unavailable.");
			}
		}

		if (!crosshairSinkInstalled_.exchange(true, std::memory_order_acq_rel)) {
			if (auto* chSrc = SKSE::GetCrosshairRefEventSource(); chSrc) {
				chSrc->AddEventSink(static_cast<RE::BSTEventSink<SKSE::CrosshairRefEvent>*>(this));
				logger::info("[Events] Installed SKSE CrosshairRefEvent sink.");
			} else {
				crosshairSinkInstalled_.store(false, std::memory_order_release);
				logger::warn("[Events] SKSE CrosshairRefEventSource unavailable.");
			}
		}

		if (!cameraSinkInstalled_.exchange(true, std::memory_order_acq_rel)) {
			if (auto* camSrc = SKSE::GetCameraEventSource(); camSrc) {
				camSrc->AddEventSink(static_cast<RE::BSTEventSink<SKSE::CameraEvent>*>(this));
				logger::info("[Events] Installed SKSE CameraEvent sink.");
			} else {
				cameraSinkInstalled_.store(false, std::memory_order_release);
				logger::warn("[Events] SKSE CameraEventSource unavailable.");
			}
		}
	}

	void EventBridge::UninstallSinks()
	{
		if (installed_.exchange(false, std::memory_order_acq_rel)) {
			if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton(); holder) {
				holder->RemoveEventSink<RE::TESHitEvent>(this);
				holder->RemoveEventSink<RE::TESCombatEvent>(this);
				holder->RemoveEventSink<RE::TESEquipEvent>(this);
				holder->RemoveEventSink<RE::TESDeathEvent>(this);
				holder->RemoveEventSink<RE::TESContainerChangedEvent>(this);
				holder->RemoveEventSink<RE::TESMagicEffectApplyEvent>(this);
				holder->RemoveEventSink<RE::TESSpellCastEvent>(this);
				holder->RemoveEventSink<RE::TESCellAttachDetachEvent>(this);
				holder->RemoveEventSink<RE::TESActivateEvent>(this);
				holder->RemoveEventSink<RE::TESQuestStageEvent>(this);
				holder->RemoveEventSink<RE::TESLockChangedEvent>(this);
				holder->RemoveEventSink<RE::TESObjectLoadedEvent>(this);
				if (auto* ftSrc = holder->GetEventSource<RE::TESFastTravelEndEvent>(); ftSrc) {
					ftSrc->RemoveEventSink(this);
				}
			}
		}
		if (uiSinkInstalled_.exchange(false, std::memory_order_acq_rel)) {
			if (auto* ui = RE::UI::GetSingleton(); ui) {
				ui->RemoveEventSink<RE::MenuOpenCloseEvent>(this);
			}
		}
		if (modEventSinkInstalled_.exchange(false, std::memory_order_acq_rel)) {
			if (auto* modSrc = SKSE::GetModCallbackEventSource(); modSrc) {
				modSrc->RemoveEventSink(static_cast<RE::BSTEventSink<SKSE::ModCallbackEvent>*>(this));
			}
		}
		if (actionSinkInstalled_.exchange(false, std::memory_order_acq_rel)) {
			if (auto* actSrc = SKSE::GetActionEventSource(); actSrc) {
				actSrc->RemoveEventSink(static_cast<RE::BSTEventSink<SKSE::ActionEvent>*>(this));
			}
		}
		if (crosshairSinkInstalled_.exchange(false, std::memory_order_acq_rel)) {
			if (auto* chSrc = SKSE::GetCrosshairRefEventSource(); chSrc) {
				chSrc->RemoveEventSink(static_cast<RE::BSTEventSink<SKSE::CrosshairRefEvent>*>(this));
			}
		}
		if (cameraSinkInstalled_.exchange(false, std::memory_order_acq_rel)) {
			if (auto* camSrc = SKSE::GetCameraEventSource(); camSrc) {
				camSrc->RemoveEventSink(static_cast<RE::BSTEventSink<SKSE::CameraEvent>*>(this));
			}
		}
	}

	void EventBridge::SetSubscribedEvents(const std::vector<std::string>& a_eventNames)
	{
		std::uint64_t mask = kNone;
		std::vector<std::string> papyrusEvents;
		for (const auto& name : a_eventNames) {
			if (name.starts_with("papyrus:")) {
				papyrusEvents.push_back(name.substr(8));
				continue;
			}
			if (AnimationEvents::IsSubscription(name)) {
				continue;  // AnimationEvents::SetFilter below reads these
			}
			if (name == "actor_hit") mask |= kActorHit;
			else if (name == "combat_state") mask |= kCombatState;
			else if (name == "actor_equip") mask |= kActorEquip;
			else if (name == "actor_death") mask |= kActorDeath;
			else if (name == "container_changed") mask |= kContainerChange;
			else if (name == "magic_effect_apply") mask |= kMagicEffect;
			else if (name == "spell_cast") mask |= kSpellCast;
			else if (name == "cell_attach_detach") mask |= kCellAttach;
			else if (name == "pre_health_damage") mask |= kPreHealthDamage;
			else if (name == "menu_open_close") mask |= kMenuOpenClose;
			else if (name == "mod_event") mask |= kModEvent;
			else if (name == "actor_activate") mask |= kActorActivate;
			else if (name == "quest_stage") mask |= kQuestStage;
			else if (name == "lock_changed") mask |= kLockChanged;
			else if (name == "object_loaded") mask |= kObjectLoaded;
			else if (name == "fast_travel_end") mask |= kFastTravelEnd;
			else if (name == "actor_action") mask |= kActorAction;
			else if (name == "crosshair_ref") mask |= kCrosshairRef;
			else if (name == "camera_state") mask |= kCameraState;
			else if (name == "projectile_impact" || name == "projectile_expired") mask |= kProjectile;
		}
		activeMask_.store(mask, std::memory_order_release);
		savingWanted_.store(std::ranges::find(a_eventNames, "game_saving") != a_eventNames.end(), std::memory_order_release);
		ProjectileWatcher::GetSingleton()->SetEnabled((mask & kProjectile) != 0);
		AnimationEvents::GetSingleton()->SetFilter(a_eventNames);
		MoreEvents::SetFilter(a_eventNames);
		Papyrus::PapyrusEventHook::GetSingleton()->SetFilter(std::move(papyrusEvents));
	}

	bool EventBridge::IsNativeEventSubscribed(std::uint64_t a_bit) const noexcept
	{
		return (activeMask_.load(std::memory_order_acquire) & a_bit) != 0;
	}

	bool EventBridge::IsGamePaused() const noexcept
	{
		return gamePaused_.load(std::memory_order_acquire);
	}

	void EventBridge::RefreshGamePausedState() noexcept
	{
		if (auto* ui = RE::UI::GetSingleton(); ui) {
			gamePaused_.store(ui->GameIsPaused(), std::memory_order_release);
		}
	}

	std::uint64_t EventBridge::PushEvent(EventSnapshot a_ev)
	{
		if (a_ev.timestampMs == 0) {
			a_ev.timestampMs = NowEpochMs();
		}
		if (a_ev.sessionGen == 0) {
			a_ev.sessionGen = Core::SessionManager::GetSingleton()->Generation();
		}

		Runtime::RuntimeTelemetry::GetSingleton()->RecordEvent(
			a_ev.timestampMs,
			a_ev.sessionGen,
			a_ev.name,
			a_ev.source,
			a_ev.payload);

		const auto    cfg = Core::ConfigManager::GetSingleton()->Get();
		std::uint64_t number = 0;
		{
			std::scoped_lock lk(mutex_);
			number = a_ev.number = ++lastNumber_;
			if (queue_.size() >= cfg.maxEventQueue) {
				// The game waits until scripts have had game_saving: something else goes.
				const auto at = queue_.size() > 1 && queue_.front().name == "game_saving" ? 1 : 0;
				queue_.erase(queue_.begin() + at);
				Core::Diagnostics::GetSingleton()->AddEventsDropped(1);
			}
			queue_.push_back(std::move(a_ev));
		}
		Core::Diagnostics::GetSingleton()->AddEventsReceived(1);
		cv_.notify_one();
		return number;
	}

	void EventBridge::AnnounceSaving()
	{
		constexpr std::chrono::milliseconds kLongest{ 300 };
		const auto number = PushEvent({ "game_saving", "skse", NowEpochMs(), Core::SessionManager::GetSingleton()->Generation(), nlohmann::json::object() });
		if (!savingWanted_.load(std::memory_order_acquire) || !Runtime::PythonRuntime::GetSingleton()->IsReady()) return;
		auto*      dispatcher = GameThreadDispatcher::GetSingleton();
		const bool own = dispatcher->IsOnGameThread();
		const auto began = std::chrono::steady_clock::now();
		const bool done = dispatcher->HoldUntil([this, number] { return finished_.load(std::memory_order_acquire) >= number || stopRequested_.load(std::memory_order_acquire); }, kLongest);
		const auto took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
		if (done) {
			logger::info("[Save] Scripts were done with game_saving in {:.1f} ms{}.", took, own ? "" : " (saved by a thread of its own)");
		} else {
			const auto text = std::format("Scripts were not done with game_saving in {} ms: what they store now is not in this save.", kLongest.count());
			logger::warn("[Save] {}", text);
			Core::Diagnostics::GetSingleton()->Record("warn", "Save", text);
		}
	}

	void EventBridge::EmitLifecycleEvent(std::string_view a_name, nlohmann::json a_payload)
	{
		PushEvent(EventSnapshot{
			std::string(a_name),
			"skse",
			NowEpochMs(),
			Core::SessionManager::GetSingleton()->Generation(),
			std::move(a_payload)
		});
	}

	void EventBridge::EmitSyntheticEvent(std::string_view a_name, std::string_view a_source, nlohmann::json a_payload)
	{
		PushEvent(EventSnapshot{
			std::string(a_name),
			std::string(a_source),
			NowEpochMs(),
			Core::SessionManager::GetSingleton()->Generation(),
			std::move(a_payload)
		});
	}

	std::vector<EventSnapshot> EventBridge::PopBatch(std::size_t a_maxCount, std::chrono::milliseconds a_waitTimeout)
	{
		if (finished_.exchange(taken_, std::memory_order_acq_rel) != taken_) GameThreadDispatcher::GetSingleton()->WakeHolder();
		std::vector<EventSnapshot> out;
		std::unique_lock lk(mutex_);
		if (queue_.empty() && !stopRequested_.load(std::memory_order_acquire)) {
			cv_.wait_for(lk, a_waitTimeout, [this] {
				return !queue_.empty() || stopRequested_.load(std::memory_order_acquire);
			});
		}
		const std::size_t take = std::min(a_maxCount, queue_.size());
		out.reserve(take);
		for (std::size_t i = 0; i < take; ++i) {
			taken_ = queue_.front().number;
			out.push_back(std::move(queue_.front()));
			queue_.pop_front();
		}
		return out;
	}

	void EventBridge::NotifyWake()
	{
		cv_.notify_all();
	}

	void EventBridge::RequestStop()
	{
		stopRequested_.store(true, std::memory_order_release);
		cv_.notify_all();
		GameThreadDispatcher::GetSingleton()->WakeHolder();
	}

	std::size_t EventBridge::QueueDepth() const
	{
		std::scoped_lock lk(mutex_);
		return queue_.size();
	}

	RE::BSEventNotifyControl EventBridge::ProcessEvent(const RE::TESHitEvent* a_event, RE::BSTEventSource<RE::TESHitEvent>*)
	{
		if (!a_event || !IsNativeEventSubscribed(kActorHit)) return RE::BSEventNotifyControl::kContinue;

		const auto targetId = SafeRefFormId(a_event->target);
		const auto causeId = SafeRefFormId(a_event->cause);
		PushEvent(EventSnapshot{
			"actor_hit",
			"native",
			0,
			0,
			nlohmann::json{
				{ "target_id", targetId },
				{ "cause_id", causeId },
				{ "source_id", a_event->source },
				{ "projectile_id", a_event->projectile },
				{ "is_power_attack", a_event->flags.any(RE::TESHitEvent::Flag::kPowerAttack) },
				{ "is_sneak_attack", a_event->flags.any(RE::TESHitEvent::Flag::kSneakAttack) },
				{ "is_bash", a_event->flags.any(RE::TESHitEvent::Flag::kBashAttack) },
				{ "is_blocked", a_event->flags.any(RE::TESHitEvent::Flag::kHitBlocked) },
				{ "target_is_player", targetId == 0x14 },
				{ "cause_is_player", causeId == 0x14 }
			}
		});
		return RE::BSEventNotifyControl::kContinue;
	}

	RE::BSEventNotifyControl EventBridge::ProcessEvent(const RE::TESCombatEvent* a_event, RE::BSTEventSource<RE::TESCombatEvent>*)
	{
		if (!a_event || !IsNativeEventSubscribed(kCombatState)) return RE::BSEventNotifyControl::kContinue;

		const auto actorId = SafeRefFormId(a_event->actor);
		const auto targetId = SafeRefFormId(a_event->targetActor);
		const auto stateVal = static_cast<std::uint32_t>(a_event->newState.get());
		const char* stateStr = stateVal == 1 ? "combat" : (stateVal == 2 ? "searching" : "none");

		PushEvent(EventSnapshot{
			"combat_state",
			"native",
			0,
			0,
			nlohmann::json{
				{ "actor_id", actorId },
				{ "target_id", targetId },
				{ "state", stateStr },
				{ "state_code", stateVal },
				{ "actor_is_player", actorId == 0x14 },
				{ "target_is_player", targetId == 0x14 }
			}
		});
		return RE::BSEventNotifyControl::kContinue;
	}

	RE::BSEventNotifyControl EventBridge::ProcessEvent(const RE::TESEquipEvent* a_event, RE::BSTEventSource<RE::TESEquipEvent>*)
	{
		if (!a_event || !IsNativeEventSubscribed(kActorEquip)) return RE::BSEventNotifyControl::kContinue;

		const auto actorId = SafeRefFormId(a_event->actor);
		PushEvent(EventSnapshot{
			"actor_equip",
			"native",
			0,
			0,
			nlohmann::json{
				{ "actor_id", actorId },
				{ "base_id", a_event->baseObject },
				{ "original_ref_id", a_event->originalRefr },
				{ "unique_id", a_event->uniqueID },
				{ "equipped", a_event->equipped },
				{ "actor_is_player", actorId == 0x14 }
			}
		});
		return RE::BSEventNotifyControl::kContinue;
	}

	RE::BSEventNotifyControl EventBridge::ProcessEvent(const RE::TESDeathEvent* a_event, RE::BSTEventSource<RE::TESDeathEvent>*)
	{
		if (!a_event || !IsNativeEventSubscribed(kActorDeath)) return RE::BSEventNotifyControl::kContinue;

		const auto dyingId = SafeRefFormId(a_event->actorDying);
		const auto killerId = SafeRefFormId(a_event->actorKiller);
		PushEvent(EventSnapshot{
			"actor_death",
			"native",
			0,
			0,
			nlohmann::json{
				{ "actor_id", dyingId },
				{ "killer_id", killerId },
				{ "dead", a_event->dead },
				{ "actor_is_player", dyingId == 0x14 },
				{ "killer_is_player", killerId == 0x14 }
			}
		});
		return RE::BSEventNotifyControl::kContinue;
	}

	RE::BSEventNotifyControl EventBridge::ProcessEvent(const RE::TESContainerChangedEvent* a_event, RE::BSTEventSource<RE::TESContainerChangedEvent>*)
	{
		if (!a_event || !IsNativeEventSubscribed(kContainerChange)) return RE::BSEventNotifyControl::kContinue;

		PushEvent(EventSnapshot{
			"container_changed",
			"native",
			0,
			0,
			nlohmann::json{
				{ "old_container_id", a_event->oldContainer },
				{ "new_container_id", a_event->newContainer },
				{ "item_id", a_event->baseObj },
				{ "count", a_event->itemCount },
				{ "unique_id", a_event->uniqueID },
				{ "involves_player", a_event->oldContainer == 0x14 || a_event->newContainer == 0x14 }
			}
		});
		return RE::BSEventNotifyControl::kContinue;
	}

	RE::BSEventNotifyControl EventBridge::ProcessEvent(const RE::TESMagicEffectApplyEvent* a_event, RE::BSTEventSource<RE::TESMagicEffectApplyEvent>*)
	{
		if (!a_event || !IsNativeEventSubscribed(kMagicEffect)) return RE::BSEventNotifyControl::kContinue;

		const auto targetId = SafeRefFormId(a_event->target);
		const auto casterId = SafeRefFormId(a_event->caster);
		PushEvent(EventSnapshot{
			"magic_effect_apply",
			"native",
			0,
			0,
			nlohmann::json{
				{ "target_id", targetId },
				{ "caster_id", casterId },
				{ "effect_id", a_event->magicEffect },
				{ "target_is_player", targetId == 0x14 },
				{ "caster_is_player", casterId == 0x14 }
			}
		});
		return RE::BSEventNotifyControl::kContinue;
	}

	RE::BSEventNotifyControl EventBridge::ProcessEvent(const RE::TESSpellCastEvent* a_event, RE::BSTEventSource<RE::TESSpellCastEvent>*)
	{
		if (!a_event || !IsNativeEventSubscribed(kSpellCast)) return RE::BSEventNotifyControl::kContinue;

		const auto casterId = SafeRefFormId(a_event->object);
		PushEvent(EventSnapshot{
			"spell_cast",
			"native",
			0,
			0,
			nlohmann::json{
				{ "caster_id", casterId },
				{ "spell_id", a_event->spell },
				{ "caster_is_player", casterId == 0x14 }
			}
		});
		return RE::BSEventNotifyControl::kContinue;
	}

	RE::BSEventNotifyControl EventBridge::ProcessEvent(const RE::TESCellAttachDetachEvent* a_event, RE::BSTEventSource<RE::TESCellAttachDetachEvent>*)
	{
		if (!a_event || !IsNativeEventSubscribed(kCellAttach)) return RE::BSEventNotifyControl::kContinue;

		PushEvent(EventSnapshot{
			"cell_attach_detach",
			"native",
			0,
			0,
			nlohmann::json{
				{ "ref_id", SafeRefFormId(a_event->reference) },
				{ "attached", a_event->attached }
			}
		});
		return RE::BSEventNotifyControl::kContinue;
	}

	RE::BSEventNotifyControl EventBridge::ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*)
	{
		RefreshGamePausedState();
		if (!a_event || !IsNativeEventSubscribed(kMenuOpenClose)) {
			return RE::BSEventNotifyControl::kContinue;
		}

		PushEvent(EventSnapshot{
			"menu_open_close",
			"native",
			0,
			0,
			nlohmann::json{
				{ "menu_name", std::string(a_event->menuName.c_str()) },
				{ "opening", a_event->opening },
				{ "game_paused", IsGamePaused() }
			}
		});
		return RE::BSEventNotifyControl::kContinue;
	}

	RE::BSEventNotifyControl EventBridge::ProcessEvent(const SKSE::ModCallbackEvent* a_event, RE::BSTEventSource<SKSE::ModCallbackEvent>*)
	{
		if (!a_event || !IsNativeEventSubscribed(kModEvent)) {
			return RE::BSEventNotifyControl::kContinue;
		}

		PushEvent(EventSnapshot{
			"mod_event",
			"skse",
			0,
			0,
			nlohmann::json{
				{ "event_name", std::string(a_event->eventName.c_str()) },
				{ "str_arg", std::string(a_event->strArg.c_str()) },
				{ "num_arg", std::isfinite(a_event->numArg) ? a_event->numArg : 0.0f },
				{ "sender_form_id", SafeFormId(a_event->sender) }
			}
		});
		return RE::BSEventNotifyControl::kContinue;
	}

	RE::BSEventNotifyControl EventBridge::ProcessEvent(const RE::TESActivateEvent* a_event, RE::BSTEventSource<RE::TESActivateEvent>*)
	{
		if (!a_event || !IsNativeEventSubscribed(kActorActivate)) {
			return RE::BSEventNotifyControl::kContinue;
		}

		const auto targetId = SafeRefFormId(a_event->objectActivated);
		const auto activatorId = SafeRefFormId(a_event->actionRef);
		PushEvent(EventSnapshot{
			"actor_activate",
			"native",
			0,
			0,
			nlohmann::json{
				{ "target_id", targetId },
				{ "activator_id", activatorId },
				{ "target_is_player", targetId == 0x14 },
				{ "activator_is_player", activatorId == 0x14 }
			}
		});
		return RE::BSEventNotifyControl::kContinue;
	}

	RE::BSEventNotifyControl EventBridge::ProcessEvent(const RE::TESQuestStageEvent* a_event, RE::BSTEventSource<RE::TESQuestStageEvent>*)
	{
		if (!a_event || !IsNativeEventSubscribed(kQuestStage)) {
			return RE::BSEventNotifyControl::kContinue;
		}

		PushEvent(EventSnapshot{
			"quest_stage",
			"native",
			0,
			0,
			nlohmann::json{
				{ "quest_id", a_event->formID },
				{ "stage", a_event->stage },
				{ "item_index", a_event->itemIndex }
			}
		});
		return RE::BSEventNotifyControl::kContinue;
	}

	RE::BSEventNotifyControl EventBridge::ProcessEvent(const RE::TESLockChangedEvent* a_event, RE::BSTEventSource<RE::TESLockChangedEvent>*)
	{
		if (!a_event || !IsNativeEventSubscribed(kLockChanged)) {
			return RE::BSEventNotifyControl::kContinue;
		}

		PushEvent(EventSnapshot{
			"lock_changed",
			"native",
			0,
			0,
			nlohmann::json{
				{ "ref_id", SafeRefFormId(a_event->lockedObject) }
			}
		});
		return RE::BSEventNotifyControl::kContinue;
	}

	RE::BSEventNotifyControl EventBridge::ProcessEvent(const RE::TESObjectLoadedEvent* a_event, RE::BSTEventSource<RE::TESObjectLoadedEvent>*)
	{
		if (!a_event || !IsNativeEventSubscribed(kObjectLoaded)) {
			return RE::BSEventNotifyControl::kContinue;
		}

		PushEvent(EventSnapshot{
			"object_loaded",
			"native",
			0,
			0,
			nlohmann::json{
				{ "ref_id", a_event->formID },
				{ "loaded", a_event->loaded }
			}
		});
		return RE::BSEventNotifyControl::kContinue;
	}

	RE::BSEventNotifyControl EventBridge::ProcessEvent(const RE::TESFastTravelEndEvent* a_event, RE::BSTEventSource<RE::TESFastTravelEndEvent>*)
	{
		if (!a_event || !IsNativeEventSubscribed(kFastTravelEnd)) {
			return RE::BSEventNotifyControl::kContinue;
		}

		PushEvent(EventSnapshot{
			"fast_travel_end",
			"native",
			0,
			0,
			nlohmann::json{
				{ "hours_elapsed", a_event->fastTravelEndHours }
			}
		});
		return RE::BSEventNotifyControl::kContinue;
	}

	RE::BSEventNotifyControl EventBridge::ProcessEvent(const SKSE::ActionEvent* a_event, RE::BSTEventSource<SKSE::ActionEvent>*)
	{
		if (!a_event || !IsNativeEventSubscribed(kActorAction)) {
			return RE::BSEventNotifyControl::kContinue;
		}

		const auto actorId = a_event->actor ? a_event->actor->GetFormID() : 0;
		const auto sourceId = a_event->sourceForm ? a_event->sourceForm->GetFormID() : 0;
		const auto actionType = a_event->type.get();
		PushEvent(EventSnapshot{
			"actor_action",
			"skse",
			0,
			0,
			nlohmann::json{
				{ "actor_id", actorId },
				{ "source_id", sourceId },
				{ "action_type", static_cast<std::uint32_t>(actionType) },
				{ "action_name", ActionTypeName(actionType) },
				{ "slot", static_cast<std::uint32_t>(a_event->slot.get()) },
				{ "actor_is_player", actorId == 0x14 }
			}
		});
		return RE::BSEventNotifyControl::kContinue;
	}

	RE::BSEventNotifyControl EventBridge::ProcessEvent(const SKSE::CrosshairRefEvent* a_event, RE::BSTEventSource<SKSE::CrosshairRefEvent>*)
	{
		if (!a_event || !IsNativeEventSubscribed(kCrosshairRef)) {
			return RE::BSEventNotifyControl::kContinue;
		}

		auto*       refr = a_event->crosshairRef.get();
		const auto  refId = (refr && !refr->IsDeleted()) ? refr->GetFormID() : 0;
		std::string name;
		if (refr && !refr->IsDeleted()) {
			if (const char* nm = refr->GetDisplayFullName(); nm && *nm) {
				name = nm;
			}
		}
		PushEvent(EventSnapshot{
			"crosshair_ref",
			"skse",
			0,
			0,
			nlohmann::json{
				{ "ref_id", refId },
				{ "has_ref", refId != 0 },
				{ "name", std::move(name) },
				{ "is_actor", refr != nullptr && refr->As<RE::Actor>() != nullptr }
			}
		});
		return RE::BSEventNotifyControl::kContinue;
	}

	RE::BSEventNotifyControl EventBridge::ProcessEvent(const SKSE::CameraEvent* a_event, RE::BSTEventSource<SKSE::CameraEvent>*)
	{
		if (!a_event || !IsNativeEventSubscribed(kCameraState)) {
			return RE::BSEventNotifyControl::kContinue;
		}

		const auto oldState = a_event->oldState ? static_cast<std::int32_t>(a_event->oldState->id) : -1;
		const auto newState = a_event->newState ? static_cast<std::int32_t>(a_event->newState->id) : -1;
		PushEvent(EventSnapshot{
			"camera_state",
			"skse",
			0,
			0,
			nlohmann::json{
				{ "old_state", oldState },
				{ "new_state", newState }
			}
		});
		return RE::BSEventNotifyControl::kContinue;
	}
}
