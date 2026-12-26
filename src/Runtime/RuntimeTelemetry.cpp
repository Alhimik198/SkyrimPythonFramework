#include "Runtime/RuntimeTelemetry.h"
#include "Engine/GameThreadDispatcher.h"

namespace SPF::Runtime
{
	RuntimeTelemetry* RuntimeTelemetry::GetSingleton()
	{
		static RuntimeTelemetry instance;
		return &instance;
	}

	void RuntimeTelemetry::RecordEvent(
		std::uint64_t         a_timestampMs,
		std::uint64_t         a_sessionGen,
		std::string_view      a_name,
		std::string_view      a_source,
		const nlohmann::json& a_payload)
	{
		std::string preview = a_payload.is_null() ? "{}" : a_payload.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
		if (preview.size() > 220) {
			preview.resize(217);
			preview += "...";
		}

		std::scoped_lock lk(eventsMutex_);
		if (events_.size() >= kMaxRecordedEvents) {
			events_.pop_front();
		}
		events_.push_back(RecordedEventSummary{
			a_timestampMs,
			a_sessionGen,
			std::string(a_name),
			std::string(a_source),
			std::move(preview)
		});
	}

	std::vector<RecordedEventSummary> RuntimeTelemetry::RecentEvents(std::size_t a_limit) const
	{
		std::scoped_lock                  lk(eventsMutex_);
		std::vector<RecordedEventSummary> out;
		const std::size_t                 count = std::min(a_limit, events_.size());
		out.reserve(count);
		for (auto it = events_.rbegin(); it != events_.rend() && out.size() < count; ++it) {
			out.push_back(*it);
		}
		return out;
	}

	std::vector<std::string> RuntimeTelemetry::GetCategories() const
	{
		std::scoped_lock lk(stateMutex_);
		return categories_;
	}

	void RuntimeTelemetry::SetModuleTexts(const std::string& a_json)
	{
		decltype(texts_) texts;
		try {
			nlohmann::json::parse(a_json).get_to(texts);
		} catch (const std::exception& e) {
			logger::warn("[UI] translations of scripts: {}", e.what());
			return;
		}
		std::scoped_lock lk(stateMutex_);
		texts_ = std::move(texts);
	}

	std::string RuntimeTelemetry::ModuleText(const std::string& a_module, const std::string& a_english) const
	{
		if (a_english.empty()) return a_english;
		std::scoped_lock lk(stateMutex_);
		const auto module = texts_.find(a_module);
		if (module == texts_.end()) return a_english;
		const auto text = module->second.find(a_english);
		return text == module->second.end() ? a_english : text->second;
	}

	std::string RuntimeTelemetry::NameOfModule(const std::string& a_module) const
	{
		std::string name = a_module;
		{
			std::scoped_lock lk(stateMutex_);
			for (const auto& mod : modules_) {
				if (mod.id == a_module && !mod.name.empty()) name = mod.name;
			}
		}
		return ModuleText(a_module, name);
	}

	void RuntimeTelemetry::PublishPythonState(const std::string& a_modulesJson, const std::string& a_mechanicsJson, const std::string& a_categoriesJson)
	{
		std::vector<std::string> cats;
		try {
			const auto jCats = nlohmann::json::parse(a_categoriesJson);
			if (jCats.is_array()) {
				for (const auto& c : jCats) {
					if (c.is_string()) cats.push_back(c.get<std::string>());
				}
			}
		} catch (...) {
		}
		std::vector<RuntimeModuleSummary>   mods;
		std::vector<RuntimeMechanicSummary> mechs;

		try {
			const auto jMods = nlohmann::json::parse(a_modulesJson);
			if (jMods.is_array()) {
				for (const auto& item : jMods) {
					if (!item.is_object()) continue;
					RuntimeModuleSummary m;
					m.id = item.value("id", "");
					m.name = item.value("name", m.id);
					m.version = item.value("version", "0.1.0");
					m.loadCount = item.value("load_count", 0);
					m.enabled = item.value("enabled", true);
					m.quarantined = item.value("quarantined", false);
					m.lastError = item.value("last_error", "");
					m.trustLevel = item.value("trust_level", "standard");
					m.calls = item.value("calls", std::uint64_t{ 0 });
					m.errors = item.value("errors", std::uint64_t{ 0 });
					m.timeouts = item.value("timeouts", std::uint64_t{ 0 });
					m.avgUs = item.value("avg_us", 0.0);
					m.maxUs = item.value("max_us", 0.0);
					m.totalMs = item.value("total_ms", 0.0);
					m.active = item.value("active", m.enabled && !m.quarantined);
					m.category = item.value("category", "");
					m.ownCategory = item.value("own_category", "");
					m.description = item.value("description", "");
					m.path = item.value("path", "");
					m.entry = item.value("entry", "main.py");
					m.exportCode = item.value("export_code", "");
					m.exportDetail = item.value("export_detail", "");
					if (const auto it = item.find("hotkeys"); it != item.end() && it->is_array()) {
						for (const auto& h : *it) {
							if (!h.is_object()) continue;
							RuntimeModuleHotkey hk;
							hk.orig = h.value("orig", "");
							hk.vk = h.value("vk", 0u);
							hk.shift = h.value("shift", false);
							hk.ctrl = h.value("ctrl", false);
							hk.alt = h.value("alt", false);
							hk.remapped = h.value("remapped", false);
							m.hotkeys.push_back(std::move(hk));
						}
					}
					mods.push_back(std::move(m));
				}
			}
		} catch (...) {
		}

		try {
			const auto jMechs = nlohmann::json::parse(a_mechanicsJson);
			if (jMechs.is_array()) {
				for (const auto& item : jMechs) {
					if (!item.is_object()) continue;
					RuntimeMechanicSummary mech;
					mech.id = item.value("id", "");
					mech.owner = item.value("owner", "");
					mech.className = item.value("class", "");
					mech.enabled = item.value("enabled", false);
					mechs.push_back(std::move(mech));
				}
			}
		} catch (...) {
		}

		std::scoped_lock lk(stateMutex_);
		modules_ = std::move(mods);
		mechanics_ = std::move(mechs);
		categories_ = std::move(cats);
	}

	void RuntimeTelemetry::PushModuleLog(std::string_view a_module, std::string_view a_kind, std::string_view a_text)
	{
		if (a_module.empty()) {
			return;
		}
		SYSTEMTIME st{};
		::GetLocalTime(&st);
		ModuleLogEntry e;
		e.time = std::format("{:02}:{:02}:{:02}", st.wHour, st.wMinute, st.wSecond);
		e.kind = a_kind;
		e.text = a_text.size() > 2000 ? std::string(a_text.substr(0, 2000)) + "..." : std::string(a_text);
		std::scoped_lock lk(moduleLogMutex_);
		e.seq = ++moduleLogSeq_;
		auto& q = moduleLogs_[std::string(a_module)];
		q.push_back(std::move(e));
		while (q.size() > kMaxModuleLogLines) {
			q.pop_front();
		}
	}

	std::vector<ModuleLogEntry> RuntimeTelemetry::GetModuleLog(const std::string& a_module) const
	{
		std::scoped_lock lk(moduleLogMutex_);
		const auto it = moduleLogs_.find(a_module);
		return it == moduleLogs_.end() ? std::vector<ModuleLogEntry>{} : std::vector<ModuleLogEntry>(it->second.begin(), it->second.end());
	}

	std::vector<std::string> RuntimeTelemetry::ModulesWithLog() const
	{
		std::scoped_lock         lk(moduleLogMutex_);
		std::vector<std::string> out;
		out.reserve(moduleLogs_.size());
		for (const auto& [id, _] : moduleLogs_) {
			out.push_back(id);
		}
		std::sort(out.begin(), out.end());
		return out;
	}

	void RuntimeTelemetry::ClearModuleLog(const std::string& a_module)
	{
		std::scoped_lock lk(moduleLogMutex_);
		if (a_module.empty()) {
			moduleLogs_.clear();
		} else {
			moduleLogs_.erase(a_module);
		}
	}

	std::vector<RuntimeModuleSummary> RuntimeTelemetry::GetModules() const
	{
		std::scoped_lock lk(stateMutex_);
		return modules_;
	}

	std::vector<RuntimeMechanicSummary> RuntimeTelemetry::GetMechanics() const
	{
		std::scoped_lock lk(stateMutex_);
		return mechanics_;
	}

	void RuntimeTelemetry::RequestInspectorRefresh(RE::FormID a_targetFormId, float a_scanRadius)
	{
		bool expected = false;
		if (!inspectorBusy_.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
			return;
		}

		{
			std::scoped_lock lk(inspectorMutex_);
			inspector_.refreshing = true;
			inspector_.targetFormId = a_targetFormId;
			inspector_.statusMessage = std::format("Querying 0x{:08X} on Game Thread...", a_targetFormId);
		}

		const bool queued = Engine::GameThreadDispatcher::GetSingleton()->PostMutation(
			"TelemetryInspectorRefresh",
			[this, a_targetFormId, a_scanRadius]() {
				// Always release the busy flag, even if a query throws, or the tab locks up.
				struct BusyReset
				{
					std::atomic<bool>& flag;
					~BusyReset() { flag.store(false, std::memory_order_release); }
				} busyReset{ inspectorBusy_ };
				auto actor = Engine::GameApi::GetActorSnapshot(a_targetFormId);
				auto ext = Engine::GameApi::GetActorExtendedSnapshot(a_targetFormId);
				auto world = Engine::GameApi::GetWorldSnapshot();
				auto nearby = Engine::GameApi::GetReferencesInRange(0x14, a_scanRadius, 32, false);

				std::scoped_lock lk(inspectorMutex_);
				inspector_.valid = true;
				inspector_.refreshing = false;
				inspector_.targetFormId = a_targetFormId;
				inspector_.actor = (actor && actor->formId != 0) ? actor : std::nullopt;
				inspector_.actorExt = (ext && ext->valid) ? ext : std::nullopt;
				inspector_.world = world;
				inspector_.nearbyRefs = nearby.value_or(std::vector<Engine::NearbyRefSnapshot>{});
				inspector_.statusMessage = inspector_.actor
					? std::format("Inspected '{}' (0x{:08X}), {} nearby ref(s)", inspector_.actor->name, a_targetFormId, inspector_.nearbyRefs.size())
					: std::format("Target 0x{:08X} not found as actor; {} nearby ref(s)", a_targetFormId, inspector_.nearbyRefs.size());
				inspectorBusy_.store(false, std::memory_order_release);
			},
			false);

		if (!queued) {
			std::scoped_lock lk(inspectorMutex_);
			inspector_.refreshing = false;
			inspector_.statusMessage = "Task queue full or unavailable.";
			inspectorBusy_.store(false, std::memory_order_release);
		}
	}

	InspectorCacheState RuntimeTelemetry::GetInspectorSnapshot() const
	{
		std::scoped_lock lk(inspectorMutex_);
		return inspector_;
	}
}
