#include "UI/VoiceInput.h"

#include "Core/Config.h"
#include "Engine/Microphone.h"
#include "Engine/Speech.h"
#include "Runtime/Whisper.h"
#include "UI/AgentChat.h"
#include "UI/Style.h"

namespace SPF::UI::VoiceInput
{
	namespace
	{
		using Style::Em;

		constexpr float kLongest = 29.0f;  // Whisper reads by 30 s
		constexpr float kShortest = 0.4f;
		constexpr int   kSilence = 250;  // of 32768: nobody has spoken

		enum class Stage
		{
			kNothing,
			kListening,
			kReading,
			kShown
		};

		std::mutex                  g_lock;
		std::optional<HotkeyChoice> g_key;
		Stage                       g_stage = Stage::kNothing;
		std::string                 g_text;
		bool                        g_good = false;
		std::uint64_t               g_until = 0;
		std::uint32_t               g_held = 0;  // the key that is down
		std::atomic<bool>           g_enabled{ true };
		std::atomic<bool>           g_visible{ false };

		void Show(std::string a_text, bool a_good, float a_seconds)
		{
			std::scoped_lock lk(g_lock);
			g_stage = Stage::kShown;
			g_text = std::move(a_text);
			g_good = a_good;
			g_until = ::GetTickCount64() + static_cast<std::uint64_t>(a_seconds * 1000.0f);
			g_visible = true;
		}

		void Heard(const std::vector<std::int16_t>& a_sound)
		{
			if (a_sound.empty()) return Show("No microphone. Choose one in the sound settings of Windows and let desktop programs use it.", false, 6.0f);
			int peak = 0;
			for (const auto value : a_sound) peak = std::max(peak, std::abs(static_cast<int>(value)));
			if (static_cast<float>(a_sound.size()) < kShortest * Engine::Microphone::kRate) return Show("Hold the key while you speak.", false, 3.0f);
			if (peak < kSilence) return Show("Nothing was heard. Is this the right microphone?", false, 4.0f);
			{
				std::scoped_lock lk(g_lock);
				g_stage = Stage::kReading;
			}
			std::string error;
			const auto  text = Runtime::Whisper::GetSingleton()->Transcribe(a_sound, error);
			if (!error.empty()) return Show(error, false, 6.0f);
			if (text.empty()) return Show("No words were understood.", false, 3.0f);
			if (!AgentChat::Say(text, true)) return Show("The AI assistant was turned off.", false, 3.0f);
			Show(text, true, 3.0f + static_cast<float>(text.size()) / 30.0f);
		}
	}

	HotkeyChoice DefaultKey() noexcept { return { VK_OEM_6, false, false, false }; }

	HotkeyChoice Key()
	{
		std::scoped_lock lk(g_lock);
		if (!g_key) g_key = AgentChat::KeptKey("talk_key", DefaultKey());
		return *g_key;
	}

	void SetKey(const HotkeyChoice& a_key)
	{
		{
			std::scoped_lock lk(g_lock);
			g_key = a_key;
		}
		Core::ConfigManager::GetSingleton()->SetUiSetting("talk_key", { a_key.vk, a_key.shift, a_key.ctrl, a_key.alt });
	}

	void SetEnabled(bool a_on) { g_enabled = a_on; }
	bool Available() { return g_enabled && AgentChat::Allowed() && Runtime::Whisper::GetSingleton()->Ready(); }

	bool Begin()
	{
		if (!g_enabled || !AgentChat::Allowed()) return false;
		if (!Available()) {
			static bool told = false;  // once: others may need this key
			if (!std::exchange(told, true)) Show("To talk to the AI, install Whisper: Control Center, AI Assistant tab.", false, 7.0f);
			return false;
		}
		const auto       key = Key().vk;
		std::scoped_lock lk(g_lock);
		if (g_stage == Stage::kListening || g_stage == Stage::kReading) return true;
		const bool started = Engine::Microphone::Start(kLongest, [](std::vector<std::int16_t> a_sound) {
			try {
				Heard(a_sound);
			} catch (const std::exception& e) {
				Show(e.what(), false, 5.0f);
			}
		});
		if (!started) return true;
		Engine::Speech::Silence();  // the player speaks now
		g_held = key;
		g_stage = Stage::kListening;
		g_visible = true;
		return true;
	}

	void OnFrame()
	{
		if (!g_visible) return;
		std::scoped_lock lk(g_lock);
		if (g_held && (::GetAsyncKeyState(static_cast<int>(g_held)) & 0x8000) == 0) {
			g_held = 0;
			Engine::Microphone::Stop();
		}
		if (g_stage == Stage::kShown && ::GetTickCount64() > g_until) {
			g_stage = Stage::kNothing;
			g_visible = false;
		}
	}

	bool Visible() { return g_visible; }

	// In English in every language of the menu, like the window for writing.
	void Draw()
	{
		Stage       stage;
		std::string text;
		bool        good;
		{
			std::scoped_lock lk(g_lock);
			stage = g_stage;
			text = g_text;
			good = g_good;
		}
		if (stage == Stage::kNothing) return;
		const auto& io = ImGui::GetIO();
		ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.8f), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
		ImGui::SetNextWindowBgAlpha(0.8f);
		constexpr auto flags = ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
		                       ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_AlwaysAutoResize;
		if (ImGui::Begin("##SPFVoice", nullptr, flags)) {
			if (stage == Stage::kListening && !Engine::Microphone::Hears()) {
				ImGui::TextColored(Style::kWarn, "%s", "Wait...");  // what is said now would be lost
			} else if (stage == Stage::kListening) {
				ImGui::TextColored(Style::kBad, "%s", "Listening");
				ImGui::SameLine();
				ImGui::PushStyleColor(ImGuiCol_PlotHistogram, Style::kGood);
				ImGui::ProgressBar(std::min(1.0f, std::sqrt(Engine::Microphone::Level())), ImVec2(Em(10.0f), 0.0f), "");
				ImGui::PopStyleColor();
			} else if (stage == Stage::kReading) {
				ImGui::TextColored(Style::kWarn, "%s", "Understanding...");
			} else {
				ImGui::PushTextWrapPos(Em(34.0f));
				if (good) ImGui::TextColored(Style::kDim, "%s", "You said:");
				ImGui::PushStyleColor(ImGuiCol_Text, good ? Style::kPlain : Style::kWarn);
				ImGui::TextUnformatted(text.c_str());
				ImGui::PopStyleColor();
				ImGui::PopTextWrapPos();
			}
		}
		ImGui::End();
	}
}
