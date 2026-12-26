#include "Engine/MoreEvents.h"

#include "Engine/EventBridge.h"
#include "Engine/GameApi.h"

#include <array>

namespace SPF::Engine::MoreEvents
{
	namespace
	{
		using json = nlohmann::json;
		using Ref = RE::NiPointer<RE::TESObjectREFR>;

		enum Kind : std::size_t
		{
			kFurniture,
			kLocation,
			kPlayerCell,
			kWeather,
			kOpenClose,
			kGrabbed,
			kLine,
			kSleepStop,
			kWaitStop,
			kBleedout,
			kStat,
			kLevel,
			kSkill,
			kDiscovered,
			kCrafted,
			kHarvested,
			kBook,
			kShout,
			kCritical,
			kDisarmed,
			kSoul,
			kTotal
		};

		constexpr std::array<std::string_view, kTotal> kNames{
			"furniture_use", "location_changed", "player_cell", "weather_changed", "open_close", "object_grabbed", "npc_line",
			"sleep_end", "wait_end", "bleedout", "tracked_stat", "level_up", "skill_up", "location_discovered", "item_crafted",
			"item_harvested", "book_read", "player_shout", "critical_hit", "disarmed", "soul_trapped"
		};

		constexpr RE::FormID     kPlayer = 0x14;
		std::atomic<std::uint32_t> g_wanted{ 0 };

		bool Wanted(Kind a_kind) noexcept { return (g_wanted.load(std::memory_order_relaxed) & (1u << a_kind)) != 0; }

		void Emit(Kind a_kind, json a_payload)
		{
			EventBridge::GetSingleton()->EmitSyntheticEvent(kNames[a_kind], "native", std::move(a_payload));
		}

		RE::FormID Id(const Ref& a_ref) { return a_ref ? a_ref->GetFormID() : 0; }
		RE::FormID Id(const RE::TESForm* a_form) { return a_form ? a_form->GetFormID() : 0; }
		std::string Text(const char* a_text) { return a_text ? a_text : ""; }

		// ---- one overload for each event of the engine

		void Tell(const RE::TESFurnitureEvent& a)
		{
			if (!Wanted(kFurniture)) return;
			const auto actor = Id(a.actor);
			Emit(kFurniture, { { "actor_id", actor }, { "furniture_id", Id(a.targetFurniture) },
								 { "entered", a.type == RE::TESFurnitureEvent::FurnitureEventType::kEnter }, { "actor_is_player", actor == kPlayer } });
		}

		void Tell(const RE::TESActorLocationChangeEvent& a)
		{
			if (!Wanted(kLocation)) return;
			const auto actor = Id(a.actor);
			Emit(kLocation, { { "actor_id", actor }, { "old_location_id", Id(a.oldLoc) }, { "new_location_id", Id(a.newLoc) },
								{ "name", a.newLoc ? Text(a.newLoc->GetFullName()) : "" }, { "actor_is_player", actor == kPlayer } });
		}

		void Tell(const RE::BGSActorCellEvent& a)
		{
			if (!Wanted(kPlayerCell)) return;
			Emit(kPlayerCell, { { "cell_id", a.cellID }, { "entered", a.flags == RE::BGSActorCellEvent::CellFlag::kEnter } });
		}

		void Tell(const RE::TESOpenCloseEvent& a)
		{
			if (!Wanted(kOpenClose)) return;
			const auto actor = Id(a.activeRef);
			Emit(kOpenClose, { { "ref_id", Id(a.ref) }, { "actor_id", actor }, { "opened", a.opened }, { "actor_is_player", actor == kPlayer } });
		}

		void Tell(const RE::TESGrabReleaseEvent& a)
		{
			if (Wanted(kGrabbed)) Emit(kGrabbed, { { "ref_id", Id(a.ref) }, { "grabbed", a.grabbed } });
		}

		void Tell(const RE::TESTopicInfoEvent& a)
		{
			// Preachers and talkers far away "speak" their lines all in one frame, unheard
			if (!Wanted(kLine) || !a.speakerRef || !a.speakerRef->Is3DLoaded()) return;
			Emit(kLine, { { "actor_id", Id(a.speakerRef) }, { "info_id", a.topicInfoFormID },
							{ "started", a.type == RE::TESTopicInfoEvent::TopicInfoEventType::kTopicBegin } });
		}

		void Tell(const RE::TESSleepStopEvent& a)
		{
			if (Wanted(kSleepStop)) Emit(kSleepStop, { { "interrupted", a.interrupted } });
		}

		void Tell(const RE::TESWaitStopEvent& a)
		{
			if (Wanted(kWaitStop)) Emit(kWaitStop, { { "interrupted", a.interrupted } });
		}

		void Tell(const RE::TESEnterBleedoutEvent& a)
		{
			if (!Wanted(kBleedout)) return;
			const auto actor = Id(a.actor);
			Emit(kBleedout, { { "actor_id", actor }, { "actor_is_player", actor == kPlayer } });
		}

		void Tell(const RE::TESTrackedStatsEvent& a)
		{
			if (Wanted(kStat)) Emit(kStat, { { "stat", Text(a.stat.c_str()) }, { "value", a.value } });
		}

		void Tell(const RE::LevelIncrease::Event& a)
		{
			if (Wanted(kLevel)) Emit(kLevel, { { "level", a.newLevel } });
		}

		void Tell(const RE::SkillIncrease::Event& a)
		{
			if (!Wanted(kSkill)) return;
			// GetActorValueName() is in the language of the game: scripts need the name all functions take
			const auto* list = RE::ActorValueList::GetSingleton();
			const auto  code = static_cast<std::int32_t>(a.actorValue);
			const auto* info = list && code >= 0 && code < std::to_underlying(RE::ActorValue::kTotal) ? list->actorValues[code] : nullptr;
			Emit(kSkill, { { "skill", info ? Text(info->enumName) : "" }, { "name", info ? Text(info->GetFullName()) : "" }, { "skill_code", code } });
		}

		void Tell(const RE::LocationDiscovery::Event& a)
		{
			if (!Wanted(kDiscovered)) return;
			Emit(kDiscovered, { { "name", a.mapMarkerData ? Text(a.mapMarkerData->locationName.GetFullName()) : "" }, { "world", Text(a.worldspaceID) } });
		}

		void Tell(const RE::ItemCrafted::Event& a)
		{
			if (Wanted(kCrafted)) Emit(kCrafted, { { "item_id", Id(a.item) } });
		}

		void Tell(const RE::TESHarvestedEvent::ItemHarvested& a)
		{
			if (!Wanted(kHarvested)) return;
			const auto actor = Id(a.harvester);
			Emit(kHarvested, { { "item_id", Id(a.produceItem) }, { "actor_id", actor }, { "actor_is_player", actor == kPlayer } });
		}

		void Tell(const RE::BooksRead::Event& a)
		{
			if (Wanted(kBook)) Emit(kBook, { { "book_id", Id(a.book) }, { "teaches", a.skillBook } });
		}

		void Tell(const RE::ShoutAttack::Event& a)
		{
			if (Wanted(kShout)) Emit(kShout, { { "shout_id", Id(a.shout) } });
		}

		void Tell(const RE::CriticalHit::Event& a)
		{
			if (Wanted(kCritical)) Emit(kCritical, { { "actor_id", Id(a.aggressor) }, { "weapon_id", Id(a.weapon) }, { "sneak", a.sneakHit } });
		}

		void Tell(const RE::DisarmedEvent::Event& a)
		{
			if (Wanted(kDisarmed)) Emit(kDisarmed, { { "actor_id", Id(a.source) }, { "target_id", Id(a.target) } });
		}

		void Tell(const RE::SoulsTrapped::Event& a)
		{
			if (Wanted(kSoul)) Emit(kSoul, { { "actor_id", Id(a.trapper) }, { "target_id", Id(a.target) } });
		}

		template <class E>
		struct Sink : RE::BSTEventSink<E>
		{
			RE::BSEventNotifyControl ProcessEvent(const E* a_event, RE::BSTEventSource<E>*) override
			{
				if (a_event && g_wanted.load(std::memory_order_relaxed) != 0) Tell(*a_event);
				return RE::BSEventNotifyControl::kContinue;
			}

			static void Listen(RE::BSTEventSource<E>* a_source)
			{
				static Sink sink;
				if (a_source) a_source->AddEventSink(&sink);
				else logger::warn("[MoreEvents] a source is missing: {}", typeid(E).name());
			}
		};
	}

	void Install()
	{
		static std::once_flag once;
		std::call_once(once, [] {
			if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton(); holder) {
				Sink<RE::TESFurnitureEvent>::Listen(holder->GetEventSource<RE::TESFurnitureEvent>());
				Sink<RE::TESActorLocationChangeEvent>::Listen(holder->GetEventSource<RE::TESActorLocationChangeEvent>());
				Sink<RE::TESOpenCloseEvent>::Listen(holder->GetEventSource<RE::TESOpenCloseEvent>());
				Sink<RE::TESGrabReleaseEvent>::Listen(holder->GetEventSource<RE::TESGrabReleaseEvent>());
				Sink<RE::TESTopicInfoEvent>::Listen(holder->GetEventSource<RE::TESTopicInfoEvent>());
				Sink<RE::TESSleepStopEvent>::Listen(holder->GetEventSource<RE::TESSleepStopEvent>());
				Sink<RE::TESWaitStopEvent>::Listen(holder->GetEventSource<RE::TESWaitStopEvent>());
				Sink<RE::TESEnterBleedoutEvent>::Listen(holder->GetEventSource<RE::TESEnterBleedoutEvent>());
				Sink<RE::TESTrackedStatsEvent>::Listen(holder->GetEventSource<RE::TESTrackedStatsEvent>());
			}
			if (auto* player = RE::PlayerCharacter::GetSingleton(); player) {
				Sink<RE::BGSActorCellEvent>::Listen(player->AsBGSActorCellEventSource());
			}
			Sink<RE::LevelIncrease::Event>::Listen(RE::LevelIncrease::GetEventSource());
			Sink<RE::SkillIncrease::Event>::Listen(RE::SkillIncrease::GetEventSource());
			Sink<RE::LocationDiscovery::Event>::Listen(RE::LocationDiscovery::GetEventSource());
			Sink<RE::ItemCrafted::Event>::Listen(RE::ItemCrafted::GetEventSource());
			Sink<RE::TESHarvestedEvent::ItemHarvested>::Listen(RE::TESHarvestedEvent::GetEventSource());
			Sink<RE::BooksRead::Event>::Listen(RE::BooksRead::GetEventSource());
			Sink<RE::ShoutAttack::Event>::Listen(RE::ShoutAttack::GetEventSource());
			Sink<RE::CriticalHit::Event>::Listen(RE::CriticalHit::GetEventSource());
			Sink<RE::DisarmedEvent::Event>::Listen(RE::DisarmedEvent::GetEventSource());
			Sink<RE::SoulsTrapped::Event>::Listen(RE::SoulsTrapped::GetEventSource());
			logger::info("[MoreEvents] {} more events are ready", static_cast<std::size_t>(kTotal));
		});
	}

	namespace
	{
		RE::FormID g_weather = 0;  // main thread only
	}

	void SetFilter(const std::vector<std::string>& a_eventNames)
	{
		std::uint32_t wanted = 0;
		for (const auto& name : a_eventNames) {
			if (const auto it = std::ranges::find(kNames, name); it != kNames.end()) wanted |= 1u << (it - kNames.begin());
		}
		g_wanted.store(wanted, std::memory_order_relaxed);
	}

	void ForgetWeather() { g_weather = 0; }

	void OnFrame()
	{
		if (!Wanted(kWeather)) return;
		const auto* sky = RE::Sky::GetSingleton();
		const auto* now = sky ? sky->currentWeather : nullptr;
		if (!now || now->GetFormID() == g_weather) return;
		const auto before = std::exchange(g_weather, now->GetFormID());
		Emit(kWeather, { { "weather_id", g_weather }, { "old_weather_id", before }, { "kind", GameApi::WeatherKind(now) } });
	}
}
