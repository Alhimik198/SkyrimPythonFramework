#pragma once

#include "Engine/GameApi.h"

namespace SPF::Runtime
{
	struct RecordedEventSummary
	{
		std::uint64_t timestampMs{ 0 };
		std::uint64_t sessionGen{ 0 };
		std::string   name;
		std::string   source;
		std::string   payloadPreview;
	};

	struct RuntimeModuleHotkey
	{
		std::string   orig;  // "vk:SCA" as written by the script (module_settings.json key)
		std::uint32_t vk{ 0 };
		bool          shift{ false };
		bool          ctrl{ false };
		bool          alt{ false };
		bool          remapped{ false };
	};

	struct RuntimeModuleSummary
	{
		std::string id;
		std::string name;
		std::string version;
		int         loadCount{ 0 };
		bool        enabled{ true };
		bool        quarantined{ false };
		std::string lastError;
		std::string trustLevel{ "standard" };
		std::uint64_t calls{ 0 };
		std::uint64_t errors{ 0 };
		std::uint64_t timeouts{ 0 };
		double      avgUs{ 0.0 };
		double      maxUs{ 0.0 };
		double      totalMs{ 0.0 };
		bool        active{ false };
		std::string category;
		std::string description;
		std::string path;   // module folder (UTF-8)
		std::string entry;  // entry file name, e.g. main.py
		std::vector<RuntimeModuleHotkey> hotkeys;
	};

	struct RuntimeMechanicSummary
	{
		std::string id;
		std::string owner;
		std::string className;
		bool        enabled{ false };
	};

	struct InspectorCacheState
	{
		bool                                  valid{ false };
		bool                                  refreshing{ false };
		RE::FormID                            targetFormId{ 0x14 };
		std::string                           statusMessage{ "Click Inspect Player or Scan Nearby" };
		std::optional<Engine::ActorSnapshot>  actor;
		std::optional<Engine::ActorExtendedSnapshot> actorExt;
		std::optional<Engine::WorldSnapshot>  world;
		std::vector<Engine::NearbyRefSnapshot> nearbyRefs;
	};

	class RuntimeTelemetry
	{
	public:
		static constexpr std::size_t kMaxRecordedEvents = 128;

		static RuntimeTelemetry* GetSingleton();

		void RecordEvent(
			std::uint64_t   a_timestampMs,
			std::uint64_t   a_sessionGen,
			std::string_view a_name,
			std::string_view a_source,
			const nlohmann::json& a_payload);
		std::vector<RecordedEventSummary> RecentEvents(std::size_t a_limit = 64) const;

		void PublishPythonState(const std::string& a_modulesJson, const std::string& a_mechanicsJson, const std::string& a_categoriesJson = "[]");
		std::vector<std::string>            GetCategories() const;
		std::vector<RuntimeModuleSummary>   GetModules() const;
		std::vector<RuntimeMechanicSummary> GetMechanics() const;

		void RequestInspectorRefresh(RE::FormID a_targetFormId, float a_scanRadius = 2048.0f);
		InspectorCacheState GetInspectorSnapshot() const;

	private:
		RuntimeTelemetry() = default;

		mutable std::mutex                eventsMutex_;
		std::deque<RecordedEventSummary>  events_;

		mutable std::mutex                  stateMutex_;
		std::vector<RuntimeModuleSummary>   modules_;
		std::vector<std::string>            categories_;
		std::vector<RuntimeMechanicSummary> mechanics_;

		mutable std::mutex  inspectorMutex_;
		InspectorCacheState inspector_;
		std::atomic<bool>   inspectorBusy_{ false };
	};
}
