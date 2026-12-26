#pragma once

#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace SPF::UI
{
	/// Control Center translations. The English text in the source is the key; a language file
	/// `SKSE/Plugins/SkyrimPythonFramework/lang/<code>.json` maps it to the translation:
	///
	///     { "_meta": { "name": "Русский", "author": "..." },
	///       "strings": { "Enable all": "Включить все", ... } }
	///
	/// Missing keys fall back to English, so a partial file is fine. An ImGui ID suffix
	/// ("Reload##x") is kept and only the visible part is translated. Render thread only.
	class Localization
	{
	public:
		struct Language
		{
			std::string code;
			std::string name;
		};

		static Localization& Get();

		void                         Load();  // reads ui_settings.json and the chosen language
		const char*                  Tr(const char* a_english);
		const std::string&           Code() const noexcept { return code_; }
		std::string                  CurrentCode() const;  // from any thread
		const std::vector<Language>& Languages() const noexcept { return languages_; }
		void                         RequestLanguage(std::string a_code);  // applied at next BeginFrame
		void                         BeginFrame();

	private:
		void ScanLanguages();
		void LoadStrings();
		void SaveSettings() const;

		mutable std::mutex                           sharedLock_;
		std::string                                  shared_{ "en" };  // a copy of code_ for other threads
		std::string                                  code_{ "en" };
		std::string                                  pending_;
		std::vector<Language>                        languages_;
		std::unordered_map<std::string, std::string> strings_;
		std::unordered_map<std::string, std::string> composed_;  // label##id cache, stable c_str
	};

	inline const char* T(const char* a_english) { return Localization::Get().Tr(a_english); }
}
