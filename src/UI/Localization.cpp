#include "UI/Localization.h"
#include "Core/Paths.h"
#include "Core/StringUtils.h"

#include <fstream>
#include <nlohmann/json.hpp>

namespace SPF::UI
{
	namespace
	{
		std::filesystem::path LangDir() { return Core::Paths::GetDataRootDir() / L"lang"; }
		std::filesystem::path SettingsPath() { return Core::Paths::GetDataRootDir() / L"ui_settings.json"; }

		nlohmann::json ReadJson(const std::filesystem::path& a_path)
		{
			std::ifstream in(a_path, std::ios::binary);
			if (!in) return {};
			auto j = nlohmann::json::parse(in, nullptr, false);
			return j.is_discarded() ? nlohmann::json{} : j;
		}
	}

	namespace
	{
		/// Until the player chooses: the language the game itself is in, if there is a file for it.
		std::string LanguageOfGame()
		{
			static constexpr std::array<std::pair<std::string_view, std::string_view>, 11> kCodes{ {
				{ "russian", "ru" }, { "german", "de" }, { "french", "fr" }, { "spanish", "es" }, { "italian", "it" }, { "polish", "pl" },
				{ "czech", "cs" }, { "japanese", "ja" }, { "chinese", "zh" }, { "portuguese", "pt" }, { "ukrainian", "uk" }
			} };
			const auto* ini = RE::INISettingCollection::GetSingleton();
			auto*       setting = ini ? const_cast<RE::INISettingCollection*>(ini)->GetSetting("sLanguage:General") : nullptr;
			const auto* name = setting && setting->GetType() == RE::Setting::Type::kString ? setting->GetString() : nullptr;
			if (!name) return "en";
			const auto low = Core::ToLowerAscii(std::string_view(name));
			const auto it = std::ranges::find(kCodes, std::string_view(low), &std::pair<std::string_view, std::string_view>::first);
			return it == kCodes.end() ? "en" : std::string(it->second);
		}
	}

	Localization& Localization::Get()
	{
		static Localization inst;
		return inst;
	}

	void Localization::Load()
	{
		const auto settings = ReadJson(SettingsPath());
		ScanLanguages();
		code_ = settings.is_object() ? settings.value("language", "") : "";
		if (code_.empty()) code_ = LanguageOfGame();
		if (std::ranges::none_of(languages_, [&](const Language& l) { return l.code == code_; })) code_ = "en";
		LoadStrings();
	}

	void Localization::ScanLanguages()
	{
		languages_.clear();
		languages_.push_back({ "en", "English" });
		std::error_code ec;
		for (const auto& entry : std::filesystem::directory_iterator(LangDir(), ec)) {
			if (!entry.is_regular_file(ec) || entry.path().extension() != L".json") continue;
			const auto code = Core::Paths::PathToUtf8(entry.path().stem());
			if (code == "en" || code.empty()) continue;
			const auto j = ReadJson(entry.path());
			std::string name = code;
			if (j.is_object() && j.contains("_meta") && j["_meta"].is_object()) {
				name = j["_meta"].value("name", code);
			}
			languages_.push_back({ code, name });
		}
	}

	std::string Localization::CurrentCode() const
	{
		std::scoped_lock lk(sharedLock_);
		return shared_;
	}

	void Localization::LoadStrings()
	{
		{
			std::scoped_lock lk(sharedLock_);
			shared_ = code_;
		}
		strings_.clear();
		composed_.clear();
		if (code_ == "en") return;
		const auto path = LangDir() / Core::Paths::Utf8ToWide(code_ + ".json");
		const auto j = ReadJson(path);
		if (!j.is_object() || !j.contains("strings") || !j["strings"].is_object()) {
			logger::warn("[UI::Localization] language '{}' not found or invalid ({}); using English", code_, Core::Paths::PathToUtf8(path));
			return;
		}
		for (const auto& [key, value] : j["strings"].items()) {
			if (value.is_string() && !value.get_ref<const std::string&>().empty()) {
				strings_.emplace(key, value.get<std::string>());
			}
		}
		logger::info("[UI::Localization] language '{}' loaded: {} strings", code_, strings_.size());
	}

	void Localization::SaveSettings() const
	{
		auto j = ReadJson(SettingsPath());
		if (!j.is_object()) j = nlohmann::json::object();
		j["language"] = code_;
		std::error_code ec;
		std::filesystem::create_directories(SettingsPath().parent_path(), ec);
		std::ofstream out(SettingsPath(), std::ios::binary | std::ios::trunc);
		out << j.dump(2);
	}

	void Localization::RequestLanguage(std::string a_code) { pending_ = std::move(a_code); }

	void Localization::BeginFrame()
	{
		if (pending_.empty()) return;
		code_ = std::move(pending_);
		pending_.clear();
		ScanLanguages();
		LoadStrings();
		SaveSettings();
	}

	const char* Localization::Tr(const char* a_english)
	{
		if (strings_.empty() || a_english == nullptr) return a_english;
		const std::string_view full(a_english);
		const auto             idPos = full.find("##");
		if (idPos == std::string_view::npos) {
			const auto it = strings_.find(std::string(full));
			return it == strings_.end() ? a_english : it->second.c_str();
		}
		if (const auto cached = composed_.find(std::string(full)); cached != composed_.end()) {
			return cached->second.c_str();
		}
		const auto  it = strings_.find(std::string(full.substr(0, idPos)));
		std::string out = it == strings_.end() ? std::string(full.substr(0, idPos)) : it->second;
		out += full.substr(idPos);
		return composed_.emplace(std::string(full), std::move(out)).first->second.c_str();
	}
}
