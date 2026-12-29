#include "Engine/QuietNpcs.h"

#include "Engine/GameThreadDispatcher.h"

namespace SPF::Engine::QuietNpcs
{
	namespace
	{
		constexpr RE::FormID kVoices = 0x876BD;  // the sound category of all voices
		constexpr std::array kSubtitles{ "bGeneralSubtitles:Interface", "bDialogueSubtitles:Interface" };

		std::atomic<std::uint64_t> g_until{ 0 };

		// Game thread only.
		bool                                    g_on = false;
		float                                   g_volume = 1.0f;
		std::array<bool, kSubtitles.size()>     g_shown{};

		RE::Setting* Find(const char* a_name)
		{
			auto* prefs = RE::INIPrefSettingCollection::GetSingleton();
			auto* found = prefs ? prefs->GetSetting(a_name) : nullptr;
			return found && found->GetType() == RE::Setting::Type::kBool ? found : nullptr;
		}

		void Apply(bool a_on)
		{
			if (g_on == a_on) return;
			g_on = a_on;
			if (auto* voices = RE::TESForm::LookupByID<RE::BGSSoundCategory>(kVoices)) {
				if (a_on) g_volume = voices->GetCategoryVolume();
				voices->SetCategoryVolume(a_on ? 0.0f : g_volume);
			}
			for (std::size_t i = 0; i < kSubtitles.size(); ++i) {
				if (auto* setting = Find(kSubtitles[i])) {
					if (a_on) g_shown[i] = setting->data.b;
					setting->data.b = a_on ? false : g_shown[i];
				}
			}
		}
	}

	bool Set(float a_seconds)
	{
		if (!std::isfinite(a_seconds)) return false;
		return GameThreadDispatcher::GetSingleton()
			->RunSyncQuery<bool>("QuietNpcs", [seconds = std::clamp(a_seconds, 0.0f, 600.0f)]() {
				g_until = seconds > 0.0f ? ::GetTickCount64() + static_cast<std::uint64_t>(seconds * 1000.0f) : 0;
				OnFrame();
				return true;
			})
			.value_or(false);
	}

	void OnFrame()
	{
		if (!g_on && !g_until.load(std::memory_order_relaxed)) return;
		if (::GetTickCount64() >= g_until) g_until = 0;
		auto*      ui = RE::UI::GetSingleton();
		const bool settings = ui && ui->IsMenuOpen(RE::JournalMenu::MENU_NAME);
		Apply(g_until && !settings);
	}

	void EndNow()
	{
		g_until = 0;
		Apply(false);
	}
}
