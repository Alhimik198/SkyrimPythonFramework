#include "Core/Config.h"
#include "Core/Paths.h"
#include "Core/StringUtils.h"

namespace SPF::Core
{
	namespace
	{
		std::string_view StripQuotes(std::string_view a_val)
		{
			if (a_val.size() >= 2 && a_val.front() == '"' && a_val.back() == '"') {
				return a_val.substr(1, a_val.size() - 2);
			}
			return a_val;
		}

		bool ParseBool(std::string_view a_val, bool a_fallback)
		{
			const auto low = ToLowerAscii(TrimAscii(a_val));
			if (low == "true" || low == "1" || low == "yes" || low == "on") return true;
			if (low == "false" || low == "0" || low == "no" || low == "off") return false;
			return a_fallback;
		}

		std::uint32_t ParseU32Clamped(std::string_view a_val, std::uint32_t a_fallback, std::uint32_t a_min, std::uint32_t a_max)
		{
			const auto t = TrimAscii(a_val);
			if (t.empty()) return a_fallback;
			std::uint32_t out = 0;
			const auto [ptr, ec] = std::from_chars(t.data(), t.data() + t.size(), out);
			if (ec != std::errc{} || ptr != t.data() + t.size()) return a_fallback;
			return std::clamp(out, a_min, a_max);
		}

		float ParseFloatClamped(std::string_view a_val, float a_fallback, float a_min, float a_max)
		{
			const auto t = TrimAscii(a_val);
			if (t.empty()) return a_fallback;
			float out = a_fallback;
			const auto [ptr, ec] = std::from_chars(t.data(), t.data() + t.size(), out);
			if (ec != std::errc{} || ptr != t.data() + t.size() || !std::isfinite(out)) return a_fallback;
			return std::clamp(out, a_min, a_max);
		}
	}

	ConfigManager* ConfigManager::GetSingleton()
	{
		static ConfigManager singleton;
		return &singleton;
	}

	void ConfigManager::Load()
	{
		RuntimeConfig loaded{};
		const auto    path = Paths::GetConfigPath();

		std::error_code ec;
		if (!std::filesystem::exists(path, ec)) {
			std::scoped_lock lk(mutex_);
			config_ = loaded;
			logger::info("[Config] Using defaults (no INI at '{}').", Paths::PathToUtf8(path));
			return;
		}

		std::ifstream in(path, std::ios::binary);
		if (!in) {
			std::scoped_lock lk(mutex_);
			config_ = loaded;
			logger::warn("[Config] Could not open '{}'; using defaults.", Paths::PathToUtf8(path));
			return;
		}

		std::string line;
		std::string section;
		while (std::getline(in, line)) {
			if (!line.empty() && line.back() == '\r') line.pop_back();
			const auto trimmed = TrimAscii(line);
			if (trimmed.empty() || trimmed.front() == ';' || trimmed.front() == '#') continue;

			if (trimmed.front() == '[' && trimmed.back() == ']') {
				section = ToLowerAscii(TrimAscii(std::string_view(trimmed).substr(1, trimmed.size() - 2)));
				continue;
			}

			const auto eq = trimmed.find('=');
			if (eq == std::string::npos) continue;

			const auto key = ToLowerAscii(TrimAscii(std::string_view(trimmed).substr(0, eq)));
			const auto val = TrimAscii(std::string_view(trimmed).substr(eq + 1));

			if (section == "runtime") {
				if (key == "enabled") loaded.enabled = ParseBool(val, loaded.enabled);
				else if (key == "python_home") loaded.pythonHome = StripQuotes(val);
				else if (key == "scripts_dir") loaded.scriptsDir = StripQuotes(val);
				else if (key == "hot_reload") loaded.hotReload = ParseBool(val, loaded.hotReload);
				else if (key == "debounce_ms") loaded.debounceMs = ParseU32Clamped(val, loaded.debounceMs, 50, 5000);
				else if (key == "write_bytecode") loaded.writeBytecode = ParseBool(val, loaded.writeBytecode);
				else if (key == "combat_hook_enabled") loaded.combatHookEnabled = ParseBool(val, loaded.combatHookEnabled);
			} else if (section == "forms") {
				if (key == "persistent_clones") loaded.persistentClones = ParseBool(val, loaded.persistentClones);
			} else if (section == "performance") {
				if (key == "game_thread_budget_us") loaded.gameThreadBudgetUs = ParseU32Clamped(val, loaded.gameThreadBudgetUs, 250, 10000);
				else if (key == "sync_query_timeout_ms") loaded.syncQueryTimeoutMs = ParseU32Clamped(val, loaded.syncQueryTimeoutMs, 25, 2000);
				else if (key == "max_event_queue") loaded.maxEventQueue = ParseU32Clamped(val, static_cast<std::uint32_t>(loaded.maxEventQueue), 64, 65536);
				else if (key == "max_task_queue") loaded.maxTaskQueue = ParseU32Clamped(val, static_cast<std::uint32_t>(loaded.maxTaskQueue), 64, 32768);
				else if (key == "event_batch_size") loaded.eventBatchSize = ParseU32Clamped(val, static_cast<std::uint32_t>(loaded.eventBatchSize), 1, 512);
			} else if (section == "security") {
				if (key == "default_trust_level" && !val.empty()) loaded.defaultTrustLevel = ToLowerAscii(val);
				else if (key == "trusted_modules") loaded.trustedModules = val;
				else if (key == "log_level" && !val.empty()) loaded.logLevel = ToLowerAscii(val);
				else if (key == "handler_timeout_ms") loaded.handlerTimeoutMs = (val == "0") ? 0 : ParseU32Clamped(val, loaded.handlerTimeoutMs, 100, 60000);
				else if (key == "quarantine_error_streak") loaded.quarantineErrorStreak = ParseU32Clamped(val, loaded.quarantineErrorStreak, 0, 100000);
				else if (key == "quarantine_timeouts") loaded.quarantineTimeouts = ParseU32Clamped(val, loaded.quarantineTimeouts, 0, 100000);
			} else if (section == "ui") {
				if (key == "enabled") loaded.uiEnabled = ParseBool(val, loaded.uiEnabled);
				else if (key == "toggle_vk") loaded.uiToggleVk = ParseU32Clamped(val, loaded.uiToggleVk, 0x08, 0xFE);
				else if (key == "toggle_shift") loaded.uiToggleShift = ParseBool(val, loaded.uiToggleShift);
				else if (key == "toggle_ctrl") loaded.uiToggleCtrl = ParseBool(val, loaded.uiToggleCtrl);
				else if (key == "toggle_alt") loaded.uiToggleAlt = ParseBool(val, loaded.uiToggleAlt);
				else if (key == "scale") loaded.uiScale = ParseFloatClamped(val, loaded.uiScale, 0.6f, 2.5f);
			}
		}

		std::scoped_lock lk(mutex_);
		config_ = std::move(loaded);
		logger::info("[Config] Loaded '{}'.", Paths::PathToUtf8(path));
	}

	RuntimeConfig ConfigManager::Get() const
	{
		std::scoped_lock lk(mutex_);
		return config_;
	}
}
