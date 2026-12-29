#include "UI/AgentChat.h"

#include "Core/Config.h"
#include "Engine/EventBridge.h"
#include "UI/Style.h"
#include "UI/VoiceInput.h"

namespace SPF::UI::AgentChat
{
	namespace
	{
		using json = nlohmann::json;
		using Style::Em;

		constexpr std::size_t kMostWaiting = 50;

		std::mutex               g_lock;
		json                     g_state = json::object();
		std::vector<Line>        g_lines;
		std::optional<HotkeyChoice> g_key;

		std::atomic<bool>          g_allowed{ false };
		std::atomic<bool>          g_available{ false };
		std::atomic<bool>          g_open{ false };
		std::atomic<std::uint64_t> g_openedAt{ 0 };
		std::atomic<bool>          g_appearing{ false };

		std::string Str(const json& a_from, const char* a_key)
		{
			const auto it = a_from.is_object() ? a_from.find(a_key) : a_from.end();
			return it != a_from.end() && it->is_string() ? it->get<std::string>() : std::string{};
		}

		// The window is in English in every language of the menu: so the author of the mod wants it.
		void DrawLine(const json& a_line)
		{
			const auto who = Str(a_line, "who");
			const auto text = Str(a_line, "text");
			if (who == "stop") {
				ImGui::TextColored(Style::kBad, "%s  %s", Str(a_line, "time").c_str(), "You pressed Stop");
				return;
			}
			const bool mine = who == "player";
			ImGui::TextColored(Style::kDim, "%s", Str(a_line, "time").c_str());
			ImGui::SameLine();
			ImGui::TextColored(mine ? Style::kWarn : Style::kGood, "%s", mine ? "You" : Str(a_line, "name").c_str());
			if (mine) {
				const auto reader = Str(a_line, "name");
				ImGui::SameLine();
				if (reader.empty()) ImGui::TextColored(Style::kDim, "%s", "sent, not read yet");
				else ImGui::TextColored(Style::kDim, "read by %s", reader.c_str());
			}
			ImGui::PushTextWrapPos(0.0f);
			ImGui::TextUnformatted(text.c_str());
			ImGui::PopTextWrapPos();
		}

		void DrawNow(const json& a_state)
		{
			const auto now = a_state.find("now");
			if (now != a_state.end() && now->is_object()) {
				ImGui::TextColored(Style::kGood, "%s", std::format("{}: {}", Str(*now, "client"), Str(*now, "text")).c_str());
			} else if (a_state.value("last_ago", 1e9) < 60.0) {
				ImGui::TextColored(Style::kGood, "%s is connected and thinks", Str(a_state, "last_client").c_str());
			} else {
				ImGui::PushStyleColor(ImGuiCol_Text, Style::kDim);
				ImGui::TextWrapped("%s", "The AI is not in the game now. It will read this when it does something here next.");
				ImGui::PopStyleColor();
			}
		}

		/// Focus given by code selects the whole text: the next letter would replace what was begun.
		bool g_deselect = false;
		int  KeepText(ImGuiInputTextCallbackData* a_data)
		{
			if (std::exchange(g_deselect, false)) {
				a_data->CursorPos = a_data->BufTextLen;
				a_data->ClearSelection();
			}
			return 0;
		}

		/// The window stays where the player has put it.
		void KeepPlace()
		{
			static ImVec4 saved{};
			const auto    pos = ImGui::GetWindowPos();
			const auto    size = ImGui::GetWindowSize();
			const ImVec4  now{ pos.x, pos.y, size.x, size.y };
			if (saved.z == 0.0f) saved = now;
			if (std::memcmp(&saved, &now, sizeof(now)) == 0 || ImGui::IsMouseDown(ImGuiMouseButton_Left)) return;
			saved = now;
			Core::ConfigManager::GetSingleton()->SetUiSetting("chat_window", { now.x, now.y, now.z, now.w });
		}
	}

	bool Say(std::string_view a_text, bool a_aloud)
	{
		const auto first = a_text.find_first_not_of(" \t\r\n");
		if (first == std::string_view::npos) return false;
		std::scoped_lock lk(g_lock);
		if (!Allowed() || g_lines.size() >= kMostWaiting) return false;
		g_lines.push_back({ std::string(a_text.substr(first, a_text.find_last_not_of(" \t\r\n") - first + 1)), a_aloud });
		return true;
	}

	void SetState(const json& a_state)
	{
		bool allowed = false;
		if (const auto clients = a_state.find("clients"); clients != a_state.end()) {
			allowed = std::ranges::any_of(*clients, [](const json& c) { return Str(c, "access") == "allowed"; });
		}
		allowed = allowed && a_state.value("enabled", false);
		const bool on = allowed && a_state.value("chat", false);
		g_allowed.store(allowed, std::memory_order_release);
		VoiceInput::SetEnabled(a_state.value("talk", false));
		g_available.store(on, std::memory_order_release);
		if (!on) SetOpen(false);
		std::scoped_lock lk(g_lock);
		g_state = a_state;
		if (!allowed) g_lines.clear();
	}

	bool Allowed() noexcept { return g_allowed.load(std::memory_order_acquire); }

	bool Available() noexcept { return g_available.load(std::memory_order_acquire); }
	bool IsOpen() noexcept { return g_open.load(std::memory_order_acquire); }

	void SetOpen(bool a_open)
	{
		if (a_open && !Available()) return;
		if (g_open.exchange(a_open, std::memory_order_acq_rel) == a_open || !a_open) return;
		g_openedAt.store(::GetTickCount64(), std::memory_order_release);
		g_appearing.store(true, std::memory_order_release);
	}

	float OpenFor() noexcept { return static_cast<float>(::GetTickCount64() - g_openedAt.load(std::memory_order_acquire)) / 1000.0f; }

	HotkeyChoice KeptKey(const char* a_name, const HotkeyChoice& a_default)
	{
		const auto kept = Core::ConfigManager::GetSingleton()->GetUiSetting(a_name);
		if (!kept.is_array() || kept.size() != 4 || !kept[0].is_number_unsigned() || !kept[1].is_boolean() || !kept[2].is_boolean() || !kept[3].is_boolean()) return a_default;
		return { kept[0].get<std::uint32_t>(), kept[1].get<bool>(), kept[2].get<bool>(), kept[3].get<bool>() };
	}

	HotkeyChoice DefaultKey() noexcept { return { VK_F6, true, false, false }; }

	HotkeyChoice Key()
	{
		std::scoped_lock lk(g_lock);
		if (!g_key) {
			g_key = KeptKey("chat_key", DefaultKey());
		}
		return *g_key;
	}

	void SetKey(const HotkeyChoice& a_key)
	{
		{
			std::scoped_lock lk(g_lock);
			g_key = a_key;
		}
		Core::ConfigManager::GetSingleton()->SetUiSetting("chat_key", { a_key.vk, a_key.shift, a_key.ctrl, a_key.alt });
	}

	std::vector<Line> TakeLines()
	{
		std::scoped_lock lk(g_lock);
		return std::exchange(g_lines, {});
	}

	void Draw()
	{
		static char        text[1600]{};
		static std::size_t shown = 0;
		static std::string last;
		json               state;
		{
			std::scoped_lock lk(g_lock);
			state = g_state;
		}
		const auto& io = ImGui::GetIO();
		const bool  appearing = g_appearing.exchange(false, std::memory_order_acq_rel);
		if (appearing) ImGui::GetIO().InputQueueCharacters.resize(0);  // the letter that opened the window

		const auto        key = Key();
		const std::string title = std::format("{} ({})###SPFAgentChat", "Write to the AI", ControlCenter::FormatHotkeyCombo(key.vk, key.shift, key.ctrl, key.alt));
		static const auto kept = Core::ConfigManager::GetSingleton()->GetUiSetting("chat_window");
		if (kept.is_array() && kept.size() == 4 && std::ranges::all_of(kept, [](const json& n) { return n.is_number(); })) {
			ImGui::SetNextWindowPos(ImVec2(std::clamp(kept[0].get<float>(), 0.0f, std::max(0.0f, io.DisplaySize.x - Em(10.0f))), std::clamp(kept[1].get<float>(), 0.0f, std::max(0.0f, io.DisplaySize.y - Em(4.0f)))), ImGuiCond_FirstUseEver);
			ImGui::SetNextWindowSize(ImVec2(kept[2].get<float>(), kept[3].get<float>()), ImGuiCond_FirstUseEver);
		} else {  // not in the middle: panels of editors stand on the right side and along the lower edge
			ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.4f, io.DisplaySize.y * 0.9f), ImGuiCond_FirstUseEver, ImVec2(0.5f, 1.0f));
			ImGui::SetNextWindowSize(ImVec2(std::min(Em(34.0f), io.DisplaySize.x * 0.9f), Em(15.0f)), ImGuiCond_FirstUseEver);
		}
		ImGui::SetNextWindowSizeConstraints(ImVec2(Em(20.0f), Em(9.0f)), io.DisplaySize);
		ImGui::SetNextWindowBgAlpha(0.88f);
		if (appearing) ImGui::SetNextWindowFocus();

		bool open = true;
		if (ImGui::Begin(title.c_str(), &open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
			KeepPlace();
			const float below = ImGui::GetFrameHeightWithSpacing();
			if (ImGui::BeginChild("lines", ImVec2(0.0f, -below), ImGuiChildFlags_None)) {
				const auto  chat = state.contains("chat_lines") ? state["chat_lines"] : json::array();
				const auto  newest = chat.empty() ? std::string{} : Str(chat.back(), "time") + Str(chat.back(), "text");
				for (const auto& line : chat) DrawLine(line);
				if (!chat.empty()) ImGui::Spacing();
				DrawNow(state);
				if (appearing || chat.size() != shown || newest != last) ImGui::SetScrollHereY(1.0f);
				shown = chat.size();
				last = newest;
			}
			ImGui::EndChild();

			const char* stop = "Stop the AI";
			ImGui::SetNextItemWidth(-(Style::BoxWidth(stop) + ImGui::GetStyle().ItemSpacing.x));
			static bool refocus = false;
			if (std::exchange(refocus, false) || appearing) {
				ImGui::SetKeyboardFocusHere();
				g_deselect = true;
			}
			if (ImGui::InputTextWithHint("##text", "Write and press Enter. Esc closes.", text, sizeof(text), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackAlways, KeepText)) {
				Say(text, false);
				text[0] = '\0';
				refocus = true;
			}
			ImGui::SameLine();
			ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.6f, 0.15f, 0.15f, 1.0f));
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.78f, 0.2f, 0.2f, 1.0f));
			ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.9f, 0.25f, 0.25f, 1.0f));
			if (ImGui::Button(stop)) {
				Engine::EventBridge::GetSingleton()->EmitSyntheticEvent("_spf_agent", "ui", json{ { "action", "stop" } });
				refocus = true;
			}
			ImGui::PopStyleColor(3);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Ends everything the AI is doing in the game, at once.");
		}
		ImGui::End();
		if (!open) SetOpen(false);
	}
}
