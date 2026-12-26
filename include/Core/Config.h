#pragma once

namespace SPF::Core
{
	struct RuntimeConfig
	{
		bool          enabled{ true };
		std::string   pythonHome;
		std::string   scriptsDir;
		bool          hotReload{ true };
		std::uint32_t debounceMs{ 3000 };
		bool          writeBytecode{ false };
		bool          combatHookEnabled{ true };
		bool          persistentClones{ false };  // experimental: recreate clones before the save loads

		std::uint32_t gameThreadBudgetUs{ 1500 };
		std::uint32_t syncQueryTimeoutMs{ 750 };
		std::size_t   maxEventQueue{ 2048 };
		std::size_t   maxTaskQueue{ 1024 };
		std::size_t   eventBatchSize{ 64 };

		std::string defaultTrustLevel{ "standard" };
		std::string trustedModules;  // comma-separated module ids allowed to run as "trusted"
		std::uint32_t handlerTimeoutMs{ 2000 };      // 0 = watchdog disabled
		std::uint32_t quarantineErrorStreak{ 10 };   // consecutive failures before a module is quarantined (0 = never)
		std::uint32_t quarantineTimeouts{ 3 };       // watchdog timeouts before quarantine (0 = never)
		std::string logLevel{ "info" };

		bool          uiEnabled{ true };
		std::uint32_t uiToggleVk{ 0x74 };  // VK_F5 = 116
		bool          uiToggleShift{ true };
		bool          uiToggleCtrl{ false };
		bool          uiToggleAlt{ false };
		float         uiScale{ 1.0f };
	};

	class ConfigManager
	{
	public:
		static ConfigManager* GetSingleton();

		void          Load();
		RuntimeConfig Get() const;
		// Values from the INI alone, without the ui_settings.json panel-hotkey override.
		RuntimeConfig ReadIniOnly() const;
		// Changes the Control Center hotkey now. a_persist=true saves it to ui_settings.json,
		// false removes the saved override (the INI value applies again on next start).
		void SetUiToggle(std::uint32_t a_vk, bool a_shift, bool a_ctrl, bool a_alt, bool a_persist);
		nlohmann::json GetUiSetting(const std::string& a_key) const;  // ui_settings.json
		void           SetUiSetting(const std::string& a_key, nlohmann::json a_value);
		void SetUiScale(float a_scale);  // chosen in the menu, kept in ui_settings.json
		static std::filesystem::path UiSettingsPath();

	private:
		ConfigManager() = default;

		mutable std::mutex mutex_;
		RuntimeConfig      config_{};
		RuntimeConfig      iniConfig_{};
	};
}
