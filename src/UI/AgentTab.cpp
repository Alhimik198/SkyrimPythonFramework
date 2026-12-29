#include "UI/AgentTab.h"

#include "Engine/EventBridge.h"
#include "Engine/Speech.h"
#include "Runtime/AgentSetup.h"
#include "Runtime/Whisper.h"
#include "UI/AgentChat.h"
#include "UI/Localization.h"
#include "UI/SmfGui.h"
#include "UI/Style.h"
#include "UI/VoiceInput.h"

namespace SPF::UI::AgentTab
{
	namespace
	{
		using json = nlohmann::json;
		namespace G = SmfGui;

		std::mutex g_lock;
		json       g_state = json::object();

		constexpr ImVec4 kGood{ 0.35f, 0.9f, 0.45f, 1.0f };
		constexpr ImVec4 kWait{ 1.0f, 0.75f, 0.3f, 1.0f };
		constexpr ImVec4 kBad{ 0.95f, 0.4f, 0.35f, 1.0f };
		constexpr ImVec4 kDim{ 0.6f, 0.6f, 0.6f, 1.0f };

		void Send(json a_payload) { Engine::EventBridge::GetSingleton()->EmitSyntheticEvent("_spf_agent", "ui", std::move(a_payload)); }

		std::string Str(const json& a_from, const char* a_key) { return a_from.is_object() ? a_from.value(a_key, std::string{}) : std::string{}; }

		void Option(const json& a_state, const char* a_key, const char* a_label, const char* a_tip)
		{
			bool on = a_state.value(a_key, true);
			if (G::Checkbox(a_label, &on)) Send({ { "action", "option" }, { "name", a_key }, { "value", on } });
			if (G::IsItemHovered()) G::SetTooltip("%s", a_tip);
		}

		void DrawNow(const json& a_state)
		{
			const auto now = a_state.contains("now") ? a_state["now"] : json{};
			const auto last = Str(a_state, "last_client");
			if (!a_state.value("enabled", true)) {
				G::TextColored(kBad, "%s", T("The assistant is off."));
			} else if (now.is_object()) {
				G::TextColored(kGood, T("%s is in control"), Str(now, "client").c_str());
				G::SameLine();
				G::Text("%s  %.0f s", Str(now, "text").c_str(), now.value("seconds", 0.0));
			} else if (!last.empty() && a_state.value("last_ago", 1e9) < 60.0) {
				G::TextColored(kGood, T("%s is connected and thinks"), last.c_str());
			} else {
				G::TextColored(kDim, "%s", T("Nobody plays now. Write to your AI: \"Look around in Skyrim\"."));
			}

			G::BeginDisabled(!now.is_object());
			G::PushStyleColor(ImGuiCol_Button, ImVec4(0.6f, 0.15f, 0.15f, 1.0f));
			if (G::Button(T("Stop"), ImVec2(Style::Em(7.0f), 0.0f))) Send({ { "action", "stop" } });
			G::PopStyleColor();
			G::EndDisabled();
			G::SameLine();
			Option(a_state, "enabled", T("Assistant on"), T("Off: no program outside the game can do anything."));
			G::SameLine();
			Option(a_state, "hud", T("Sign on the screen"), T("Shows what the AI does while it plays."));
			G::SameLine();
			Option(a_state, "interrupt", T("My movement keys stop it"), T("Press a movement key and control is yours again."));
			G::SameLine();
			const auto key = AgentChat::Key();
			Option(a_state, "chat", std::format("{} ({})###chat", T("Window for writing to the AI"), ControlCenter::FormatHotkeyCombo(key.vk, key.shift, key.ctrl, key.alt)).c_str(),
				T("A small window over the game. Change its key on the Settings tab."));
		}

		void DrawVoice(const json& a_state)
		{
			const auto name = Str(a_state, "voice_name");
			const auto send = [](const char* a_name, json a_value) { Send({ { "action", "voice" }, { "name", a_name }, { "value", std::move(a_value) } }); };
			Option(a_state, "voice", T("The AI may speak aloud"), T("With the voices of Windows. More of them: Windows settings, Time and language, Speech."));
			G::BeginDisabled(!a_state.value("voice", true));
			const auto voices = Engine::Speech::Voices(false);
			const auto chosen = std::ranges::find(voices, name, &Engine::Speech::Voice::id);
			G::SetNextItemWidth(Style::Em(22.0f));
			const auto added = a_state.value("voices", json::array());  // of programs that the player has put into the folder
			std::string title = chosen != voices.end() ? chosen->name : T("By the language of the text");
			bool        program = false;
			for (const auto& v : added) {
				if (Str(v, "id") == name) {
					title = Str(v, "name");
					program = true;
				}
			}
			if (G::BeginCombo(T("Voice"), title.c_str())) {
				if (G::Selectable(T("By the language of the text"), chosen == voices.end() && !program)) send("voice_name", "");
				for (const auto& v : voices) {
					if (G::Selectable(std::format("{}##{}", v.name, v.id).c_str(), v.id == name)) send("voice_name", v.id);
				}
				for (const auto& v : added) {
					const auto id = Str(v, "id");
					if (G::Selectable(std::format("{}##{}", Str(v, "name"), id).c_str(), id == name)) send("voice_name", id);
				}
				G::EndCombo();
			}
			if (G::IsItemHovered()) G::SetTooltip("%s", T("A voice reads only its own language. A text in another one gets a voice that can."));
			G::SameLine();
			G::SetNextItemWidth(Style::Em(10.0f));
			int volume = a_state.value("voice_volume", 100);
			if (G::SliderInt(T("Volume"), &volume, 0, 100, "%d%%")) send("voice_volume", volume);
			G::SameLine();
			if (G::Button(T("Listen"))) send("try", true);
			if (const auto said = Str(a_state, "voice_state"); program && said == "...") G::TextColored(kWait, "%s", T("The voice is getting ready; until then a voice of Windows speaks"));
			else if (program && !said.empty()) G::TextColored(kBad, "%s: %s", T("The voice program does not work; a voice of Windows speaks"), said.c_str());
			G::EndDisabled();
		}

		void DrawTalk(const json& a_state)
		{
			using Runtime::Whisper;
			auto*      whisper = Whisper::GetSingleton();
			const auto state = whisper->GetState();
			const auto kind = whisper->Chosen();
			const bool there = state.installed[static_cast<int>(kind)];
			const auto key = VoiceInput::Key();
			Option(a_state, "talk", std::format("{} ({})###talk", T("Talk to the AI: hold the key and speak"), ControlCenter::FormatHotkeyCombo(key.vk, key.shift, key.ctrl, key.alt)).c_str(),
				T("Your words are turned into text on this computer and sent nowhere else but to your AI. Any language. Change the key on the Settings tab."));
			G::SameLine();
			if (there) G::TextColored(kGood, "%s", T("Whisper is installed"));
			else G::TextColored(kWait, "%s", T("Whisper is not installed"));

			const auto title = [](Whisper::Kind a_kind) {
				return std::format("{} ({} MB)", a_kind == Whisper::Kind::kBest ? T("Accurate, for NVIDIA cards") : T("Quick, for any computer"), Whisper::Megabytes(a_kind));
			};
			G::BeginDisabled(state.busy);
			G::SetNextItemWidth(Style::Em(22.0f));
			if (G::BeginCombo("##whisper", title(kind).c_str())) {
				for (const auto one : { Whisper::Kind::kQuick, Whisper::Kind::kBest }) {
					if (one == Whisper::Kind::kBest && !Whisper::HasNvidia()) continue;
					if (G::Selectable(title(one).c_str(), one == kind)) whisper->Choose(one);
				}
				G::EndCombo();
			}
			G::EndDisabled();
			G::SameLine();
			if (state.busy) {
				G::ProgressBar(state.part, ImVec2(Style::Em(14.0f), 0.0f), std::format("{} {:.0f}%", state.file, state.part * 100.0f).c_str());
				G::SameLine();
				if (G::Button(T("Cancel"))) whisper->Cancel();
			} else if (there) {
				if (G::Button(T("Remove Whisper"))) whisper->Remove(kind);
			} else {
				if (G::Button(T("Download and install Whisper"))) whisper->Install(kind);
				if (G::IsItemHovered()) G::SetTooltip("%s", T("whisper.cpp from GitHub and a model from Hugging Face, both free (MIT license)."));
			}
			if (!state.busy && !state.error.empty()) G::TextColored(kBad, "%s: %s", T("Whisper was not installed"), state.error.c_str());
		}

		void DrawPrograms(const json& a_state)
		{
			const auto clients = a_state.contains("clients") ? a_state["clients"] : json::array();
			if (clients.empty()) {
				G::TextDisabled("%s", T("No program has asked for access yet."));
				return;
			}
			if (!G::BeginTable("SPFAgents", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) return;
			G::TableSetupColumn(T("Program"));
			G::TableSetupColumn(T("Access"));
			G::TableSetupColumn(T("Last seen"));
			G::TableSetupColumn("##do");
			G::TableHeadersRow();
			for (const auto& c : clients) {
				const auto id = Str(c, "id");
				const auto access = Str(c, "access");
				G::PushID(id.c_str());
				G::TableNextRow();
				G::TableNextColumn();
				G::TextUnformatted(Str(c, "title").c_str());
				G::TableNextColumn();
				if (access == "allowed") G::TextColored(kGood, "%s", T("Allowed for good"));
				else if (access == "pending") G::TextColored(kWait, "%s", T("Asks for access"));
				else G::TextColored(kBad, "%s", T("Not allowed"));
				G::TableNextColumn();
				G::Text("%s  (%d)", Str(c, "last").c_str(), c.value("calls", 0));
				G::TableNextColumn();
				if (access != "allowed") {
					if (G::SmallButton(T("Allow"))) Send({ { "action", "allow" }, { "id", id } });
					G::SameLine();
				} else {
					if (G::SmallButton(T("Revoke"))) Send({ { "action", "deny" }, { "id", id } });
					G::SameLine();
				}
				if (G::SmallButton(T("Forget"))) Send({ { "action", "forget" }, { "id", id } });
				G::PopID();
			}
			G::EndTable();
		}

		void DrawSkills(const Runtime::AgentSetup::State& a_state)
		{
			auto* setup = Runtime::AgentSetup::GetSingleton();
			bool  any = false, none = false, old = false, desktop = false;
			for (const auto& app : a_state.apps) {
				any |= !app.skills.empty();
				none |= app.skills == "none";
				old |= app.skills == "old";
				desktop |= app.found && app.id == "claude-desktop";
			}
			if (!any && !desktop) return;
			G::AlignTextToFramePadding();
			G::TextUnformatted(T("Skills: instructions that teach the AI to play and to write scripts well."));
			if (any) {
				if (none || old) {
					if (G::Button(none ? T("Install the skills") : T("Update the skills"))) setup->InstallSkills();
					if (G::IsItemHovered()) G::SetTooltip("%s", T("For Claude Code, Codex and Cursor. Skills you have changed are kept in a backup."));
				} else {
					G::AlignTextToFramePadding();
					G::TextColored(kGood, "%s", T("The skills are installed"));
				}
			}
			if (desktop) {
				if (any) G::SameLine();
				if (G::Button(T("Skill for Claude Desktop"))) setup->ShowSkillZip();
				if (G::IsItemHovered()) G::SetTooltip("%s", T("Shows a zip file. Add it in the settings of Claude Desktop, on the page of skills."));
			}
		}

		void DrawConnect()
		{
			auto*      setup = Runtime::AgentSetup::GetSingleton();
			setup->Refresh();  // it may have been connected by hand
			const auto state = setup->GetState();
			if (!state.ready) {
				if (state.busy) G::TextColored(kWait, "%s", T("Preparing files..."));
				else G::TextColored(kBad, T("The files are not ready: %s"), state.error.c_str());
				if (!state.busy && G::Button(T("Try again"))) setup->Start();
				return;
			}
			G::TextWrapped("%s", T("Press a button once. After that the program connects by itself, each time you play."));
			G::BeginDisabled(state.busy);
			bool first = true;
			for (const auto& app : state.apps) {
				if (!app.found) continue;
				if (!std::exchange(first, false)) G::SameLine(0.0f, 16.0f);
				G::PushID(app.id.c_str());
				if (app.id == "claude-desktop") {
					if (G::Button("Claude Desktop")) setup->ShowExtension();
					if (G::IsItemHovered()) G::SetTooltip("%s", T("Shows the extension file. Double-click it and press Install."));
				} else if (app.connected) {
					G::AlignTextToFramePadding();
					G::TextColored(kGood, "%s", app.title.c_str());
					G::SameLine();
					G::TextUnformatted(T("connected"));
					G::SameLine();
					if (G::Button(T("Disconnect"))) setup->Connect(app.id, false);
				} else if (G::Button(std::format("{} {}", T("Connect"), app.title).c_str())) {
					setup->Connect(app.id, true);
				}
				G::PopID();
			}
			if (G::Button(T("Copy the command for Claude Code"))) G::SetClipboardText(setup->Command().c_str());
			G::SameLine();
			if (G::Button(T("Copy the settings for other programs"))) G::SetClipboardText(setup->Settings().c_str());
			G::SameLine();
			if (G::Button(T("Test the connection"))) setup->Check();
			DrawSkills(state);
			G::EndDisabled();
			if (state.busy) G::TextColored(kWait, "%s", T("Working..."));
			else if (!state.answer.empty()) G::TextWrapped("%s", state.answer.c_str());
		}

		void DrawJournal(const json& a_state)
		{
			const auto journal = a_state.contains("journal") ? a_state["journal"] : json::array();
			G::Text(T("Actions: %d, failed: %d"), a_state.value("done", 0), a_state.value("failed", 0));
			G::SameLine();
			if (G::SmallButton(T("Copy"))) {
				std::string all;
				for (const auto& j : journal) {
					all += std::format("{} {} {} {} -> {} ({:.1f} s)\n", Str(j, "time"), Str(j, "client"), Str(j, "tool"), Str(j, "args"), Str(j, "answer"), j.value("seconds", 0.0));
				}
				G::SetClipboardText(all.c_str());
			}
			if (!G::BeginTable("SPFAgentJournal", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp)) return;
			G::TableSetupScrollFreeze(0, 1);
			G::TableSetupColumn(T("Time"), ImGuiTableColumnFlags_WidthFixed, 70.0f);
			G::TableSetupColumn(T("Action"));
			G::TableSetupColumn(T("Answer"));
			G::TableSetupColumn(T("Seconds"), ImGuiTableColumnFlags_WidthFixed, 60.0f);
			G::TableHeadersRow();
			for (auto it = journal.rbegin(); it != journal.rend(); ++it) {
				const auto tool = Str(*it, "tool"), args = Str(*it, "args"), answer = Str(*it, "answer");
				G::TableNextRow();
				G::TableNextColumn();
				G::TextUnformatted(Str(*it, "time").c_str());
				if (G::IsItemHovered()) G::SetTooltip("%s", Str(*it, "client").c_str());
				G::TableNextColumn();
				G::Text("%s %s", tool.c_str(), args.c_str());
				G::TableNextColumn();
				if (it->value("ok", true)) G::TextUnformatted(answer.c_str());
				else G::TextColored(kBad, "%s", answer.c_str());
				if (G::IsItemHovered()) G::SetTooltip("%s", Str(*it, "full").c_str());
				G::TableNextColumn();
				G::Text("%.1f", it->value("seconds", 0.0));
			}
			G::EndTable();
		}
	}

	void Publish(const std::string& a_json)
	{
		auto state = json::parse(a_json, nullptr, false);
		if (!state.is_object()) return;
		AgentChat::SetState(state);
		std::scoped_lock lk(g_lock);
		g_state = std::move(state);
	}

	void Draw()
	{
		json state;
		{
			std::scoped_lock lk(g_lock);
			state = g_state;
		}
		DrawNow(state);
		DrawVoice(state);
		DrawTalk(state);
		G::Separator();
		if (G::CollapsingHeader(T("Programs with access"), ImGuiTreeNodeFlags_DefaultOpen)) DrawPrograms(state);
		if (G::CollapsingHeader(T("Connect a program"), ImGuiTreeNodeFlags_DefaultOpen)) DrawConnect();
		G::Separator();
		DrawJournal(state);
	}
}
