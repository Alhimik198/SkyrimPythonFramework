// The pages players see first: "Scripts" (a list and the card of one script) and "Settings".
#include "Core/Config.h"
#include "Core/StringUtils.h"
#include "Engine/EventBridge.h"
#include "Runtime/AgentSetup.h"
#include "Runtime/PythonRuntime.h"
#include "Runtime/RuntimeTelemetry.h"
#include "UI/AgentChat.h"
#include "UI/VoiceInput.h"
#include "UI/ControlCenter.h"
#include "UI/Localization.h"
#include "UI/ScriptEditor.h"
#include "UI/SmfGui.h"
#include "UI/Style.h"

namespace SPF::UI
{
	namespace G = SmfGui;
	using namespace Style;
	using Module = Runtime::RuntimeModuleSummary;

	namespace
	{
		void Emit(const char* a_name, nlohmann::json a_payload)
		{
			Engine::EventBridge::GetSingleton()->EmitSyntheticEvent(a_name, "ui", std::move(a_payload));
		}

		void Enable(const Module& a_mod, bool a_on)
		{
			if (a_mod.enabled != a_on) Emit("_spf_module_enable", { { "module_id", a_mod.id }, { "enable", a_on } });
		}

		std::string Text(const Module& a_mod, const std::string& a_english) { return Runtime::RuntimeTelemetry::GetSingleton()->ModuleText(a_mod.id, a_english); }
		std::string NameOf(const Module& a_mod) { return Text(a_mod, a_mod.name.empty() ? a_mod.id : a_mod.name); }

		/// Only the author's part: the list of used mods, added below it, is for the card.
		std::string AboutOf(const Module& a_mod)
		{
			const auto end = a_mod.description.find("\nUses if installed: ");
			const auto end2 = a_mod.description.find("\nRequires: ");
			return a_mod.description.substr(0, std::min(end, end2));
		}

		std::string CategoryText(const std::string& a_name)
		{
			// Names of the categories that come with scripts; the player's own stay as written.
			static const std::array known{ T("Gameplay"), T("Immersion"), T("Tests & Debug"), T("AI") };
			(void)known;
			return a_name.empty() ? std::string(T("Without a group")) : std::string(T(a_name.c_str()));
		}

		std::string KeyName(std::uint32_t a_vk) { return ControlCenter::FormatHotkeyCombo(a_vk, false, false, false); }

		const std::vector<std::uint32_t>& EditableKeys()
		{
			static const std::vector<std::uint32_t> keys = [] {
				std::vector<std::uint32_t> v;
				for (std::uint32_t k = 0x70; k <= 0x7B; ++k) v.push_back(k);
				for (std::uint32_t k = 'A'; k <= 'Z'; ++k) v.push_back(k);
				for (std::uint32_t k = '0'; k <= '9'; ++k) v.push_back(k);
				for (std::uint32_t k = 0x60; k <= 0x69; ++k) v.push_back(k);
				for (std::uint32_t k : { 0x2Du, 0x2Eu, 0x24u, 0x23u, 0x21u, 0x22u, 0x20u, 0xDBu, 0xDDu, 0xBAu, 0xDEu, 0xBCu, 0xBEu, 0xBFu, 0xDCu, 0xC0u, 0xBDu, 0xBBu }) v.push_back(k);
				return v;
			}();
			return keys;
		}

		bool Broken(const Module& a_mod) { return a_mod.quarantined || !a_mod.lastError.empty(); }

		/// Case does not matter, also for Russian: names are compared in lower case of the system.
		std::string Lower(const std::string& a_text)
		{
			std::wstring wide(static_cast<std::size_t>(::MultiByteToWideChar(CP_UTF8, 0, a_text.data(), static_cast<int>(a_text.size()), nullptr, 0)), L'\0');
			::MultiByteToWideChar(CP_UTF8, 0, a_text.data(), static_cast<int>(a_text.size()), wide.data(), static_cast<int>(wide.size()));
			::CharLowerBuffW(wide.data(), static_cast<DWORD>(wide.size()));
			std::string out(static_cast<std::size_t>(::WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr)), '\0');
			::WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), static_cast<int>(out.size()), nullptr, nullptr);
			return out;
		}
	}

	int ControlCenter::HotkeyUses(std::uint32_t a_vk, bool a_shift, bool a_ctrl, bool a_alt) const
	{
		const auto cfg = Core::ConfigManager::GetSingleton()->Get();
		int        count = cfg.uiEnabled && cfg.uiToggleVk == a_vk && cfg.uiToggleShift == a_shift && cfg.uiToggleCtrl == a_ctrl && cfg.uiToggleAlt == a_alt;
		count += VoiceInput::Available() && VoiceInput::Key() == HotkeyChoice{ a_vk, a_shift, a_ctrl, a_alt };
		count += AgentChat::Available() && AgentChat::Key() == HotkeyChoice{ a_vk, a_shift, a_ctrl, a_alt };
		for (const auto& hk : ListRegisteredHotkeys()) count += hk.MatchesKey(a_vk, a_shift, a_ctrl, a_alt);
		return count;
	}

	/// The inside of a popup that picks a key. Returns 1 for "Apply", 2 for "Reset to default".
	int ControlCenter::DrawHotkeyPicker(HotkeyChoice& a_choice, const HotkeyChoice& a_now)
	{
		const auto& keys = EditableKeys();
		G::SetNextItemWidth(Em(9.0f));
		if (G::BeginCombo("##key", KeyName(a_choice.vk).c_str(), ImGuiComboFlags_HeightLarge)) {
			for (const auto vk : keys) {
				if (G::Selectable(KeyName(vk).c_str(), vk == a_choice.vk)) a_choice.vk = vk;
			}
			G::EndCombo();
		}
		G::Checkbox("Shift", &a_choice.shift);
		G::SameLine();
		G::Checkbox("Ctrl", &a_choice.ctrl);
		G::SameLine();
		G::Checkbox("Alt", &a_choice.alt);
		if (a_choice != a_now && HotkeyUses(a_choice.vk, a_choice.shift, a_choice.ctrl, a_choice.alt) > 0) {
			G::TextColored(kWarn, "%s", T("Already used by another hotkey!"));
		}
		int out = 0;
		if (G::Button(T("Apply"))) out = 1;
		G::SameLine();
		if (G::Button(T("Reset to default"))) out = 2;
		G::SameLine();
		if (G::Button(T("Cancel")) || out) G::CloseCurrentPopup();
		return out;
	}

	void ControlCenter::DrawScriptHotkeys(const Module& a_mod)
	{
		static HotkeyChoice choice;
		Caption(T("Keys"));
		for (std::size_t i = 0; i < a_mod.hotkeys.size(); ++i) {
			const auto&        hk = a_mod.hotkeys[i];
			const HotkeyChoice now{ hk.vk, hk.shift, hk.ctrl, hk.alt };
			G::PushID(static_cast<int>(i));
			if (i > 0) G::SameLine();
			if (G::Button((FormatHotkeyCombo(hk.vk, hk.shift, hk.ctrl, hk.alt) + (hk.remapped ? " *" : "")).c_str())) {
				choice = now;
				G::OpenPopup("spf_hotkey");
			}
			if (G::IsItemHovered()) G::SetTooltip("%s", T("Click to change this hotkey. * = changed by you."));
			if (G::BeginPopup("spf_hotkey")) {
				const int done = DrawHotkeyPicker(choice, now);
				if (done == 1) {
					Emit("_spf_module_hotkey", { { "module_id", a_mod.id }, { "orig", hk.orig }, { "vk", choice.vk }, { "shift", choice.shift }, { "ctrl", choice.ctrl }, { "alt", choice.alt } });
				} else if (done == 2) {
					Emit("_spf_module_hotkey", { { "module_id", a_mod.id }, { "orig", hk.orig }, { "reset", true } });
				}
				G::EndPopup();
			}
			G::PopID();
		}
	}

	/// A name for a new group; a_script goes there at once. True when it was made.
	static bool NewGroup(const std::string& a_script)
	{
		static char fresh[48] = {};
		G::SetNextItemWidth(Em(12.0f));
		const bool enter = G::InputTextWithHint("##new", T("Name of the group"), fresh, sizeof(fresh), ImGuiInputTextFlags_EnterReturnsTrue);
		const auto groups = Runtime::RuntimeTelemetry::GetSingleton()->GetCategories();
		const bool taken = std::ranges::any_of(groups, [](const std::string& g) { return g == fresh || CategoryText(g) == fresh; });
		G::SameLine();
		G::BeginDisabled(taken || !fresh[0]);
		const bool add = G::Button(T("Create"));
		G::EndDisabled();
		if (taken) G::TextColored(kWarn, "%s", T("There is such a group already."));
		if (!(add || enter) || taken || !fresh[0]) return false;
		Emit("_spf_category", { { "action", "add" }, { "name", std::string(fresh) } });
		if (!a_script.empty()) Emit("_spf_module_category", { { "module_id", a_script }, { "category", std::string(fresh) } });
		fresh[0] = '\0';
		G::CloseCurrentPopup();
		return true;
	}

	static void MoveToGroup(const std::string& a_script, const std::string& a_group)
	{
		Emit("_spf_module_category", { { "module_id", a_script }, { "category", a_group } });
	}

	/// On the card: the group of the script.
	static void GroupChoice(const Module& a_mod)
	{
		const auto groups = Runtime::RuntimeTelemetry::GetSingleton()->GetCategories();
		const auto now = std::ranges::find(groups, a_mod.category) != groups.end() ? a_mod.category : std::string{};
		G::AlignTextToFramePadding();
		Caption(T("Group"));
		G::SameLine();
		G::SetNextItemWidth(Em(14.0f));
		if (G::BeginCombo("##group", CategoryText(now).c_str(), ImGuiComboFlags_HeightLarge)) {
			for (const auto& group : groups) {
				if (G::Selectable(CategoryText(group).c_str(), group == now)) MoveToGroup(a_mod.id, group);
			}
			if (G::Selectable(CategoryText({}).c_str(), now.empty())) MoveToGroup(a_mod.id, {});
			G::Separator();
			Caption(T("Into a new group"));
			NewGroup(a_mod.id);
			G::EndCombo();
		}
	}

	/// The group that the script will have at other players; the player's own list stays as it is.
	static void ArchiveGroup(const Module& a_mod, std::string& a_group)
	{
		auto groups = Runtime::RuntimeTelemetry::GetSingleton()->GetCategories();
		if (std::ranges::find(groups, a_mod.ownCategory) == groups.end()) groups.push_back(a_mod.ownCategory);
		if (!a_mod.ownCategory.empty()) groups.emplace_back();
		G::AlignTextToFramePadding();
		Caption(T("Group"));
		G::SameLine();
		G::SetNextItemWidth(Em(12.0f));
		if (G::BeginCombo("##archive_group", CategoryText(a_group).c_str(), ImGuiComboFlags_HeightLarge)) {
			for (const auto& group : groups) {
				if (G::Selectable(CategoryText(group).c_str(), group == a_group)) a_group = group;
			}
			G::EndCombo();
		}
		if (G::IsItemHovered()) G::SetTooltip("%s", T("Other players will find the script in this group. Nothing changes in your own list."));
	}

	/// On the card: a copy of the script as an archive that any mod manager installs.
	static void SaveAsMod(const Module& a_mod)
	{
		static char name[128] = {};
		static std::string group;
		static bool typeName = false, asked = false;
		if (G::Button(T("Save as a mod"))) {
			std::snprintf(name, sizeof(name), "%s", a_mod.name.c_str());
			for (char& c : name) {
				if (c && std::strchr("<>:\"/\\|?*", c)) c = ' ';
			}
			group = a_mod.ownCategory;
			typeName = true;
			asked = false;
			G::OpenPopup("spf_export");
		}
		if (G::IsItemHovered()) G::SetTooltip("%s", T("Makes an archive with this script. Mod Organizer 2 or Vortex installs it as a separate mod."));
		if (!G::BeginPopup("spf_export")) return;
		G::Text(T("Save \"%s\" as a separate mod"), NameOf(a_mod).c_str());
		if (std::exchange(typeName, false)) G::SetKeyboardFocusHere();
		G::SetNextItemWidth(Em(18.0f));
		const bool enter = G::InputTextWithHint("##mod", T("Name of the mod"), name, sizeof(name), ImGuiInputTextFlags_EnterReturnsTrue);
		ArchiveGroup(a_mod, group);
		G::SameLine();
		G::BeginDisabled(!name[0]);
		const bool save = G::Button(T("Save"));
		G::EndDisabled();
		if (const auto logs = SKSE::log::log_directory(); (save || enter) && name[0] && logs) {
			const auto folder = (*logs / "SPF_Mods").u8string();
			Emit("_spf_module_export", { { "module_id", a_mod.id }, { "name", std::string(name) }, { "category", group }, { "folder", std::string(folder.begin(), folder.end()) } });
			asked = true;
		}
		G::PushTextWrapPos(Em(26.0f));
		if (asked && a_mod.exportCode == "ok") {
			G::PushStyleColor(ImGuiCol_Text, kGood);
			G::TextWrapped("%s", T("Saved. Install this archive in your mod manager like any other mod."));
			G::PopStyleColor();
			G::TextWrapped("%s", a_mod.exportDetail.c_str());
			if (G::Button(T("Show in the folder"))) {
				Runtime::AgentSetup::ShowFile(std::u8string(a_mod.exportDetail.begin(), a_mod.exportDetail.end()));
			}
		} else if (asked && !a_mod.exportCode.empty()) {
			const char* why = a_mod.exportCode == "bad_name" ? T("A mod cannot have this name. Do without the signs < > : \" / \\ | ? * and a dot at the end.") : T("It did not work:");
			G::PushStyleColor(ImGuiCol_Text, kWarn);
			G::TextWrapped("%s", why);
			G::PopStyleColor();
			if (a_mod.exportCode == "failed") G::TextWrapped("%s", a_mod.exportDetail.c_str());
		} else {
			G::PushStyleColor(ImGuiCol_Text, kSoft);
			G::TextWrapped("%s", T("The script itself stays where it is. In Mod Organizer 2: the button \"Install a new mod from an archive\"."));
			G::PopStyleColor();
		}
		G::PopTextWrapPos();
		G::EndPopup();
	}

	void ControlCenter::DrawScriptMenu(const Module& a_mod)
	{
		static bool askDelete = false;
		if (G::Button("...")) G::OpenPopup("spf_more");
		if (G::IsItemHovered()) G::SetTooltip("%s", T("More actions"));
		if (G::BeginPopup("spf_more")) {
			if (G::Selectable(T("Restart the script"))) Emit("_spf_reload_module", { { "module_id", a_mod.id } });
			if (!a_mod.path.empty()) {
				G::Separator();
				G::PushStyleColor(ImGuiCol_Text, kBad);
				if (G::Selectable(T("Delete the script..."))) askDelete = true;
				G::PopStyleColor();
			}
			G::EndPopup();
		}
		if (std::exchange(askDelete, false)) G::OpenPopup("spf_delete");  // not from inside the other popup
		if (G::BeginPopup("spf_delete")) {
			G::Text(T("Delete \"%s\"?"), NameOf(a_mod).c_str());
			G::PushTextWrapPos(Em(24.0f));
			G::TextWrapped("%s", T("Its folder goes to the Recycle Bin, you can restore it from there."));
			G::TextDisabled("%s", a_mod.path.c_str());
			G::PopTextWrapPos();
			if (G::Button(T("Delete"))) {
				Emit("_spf_module_delete", { { "module_id", a_mod.id } });
				G::CloseCurrentPopup();
			}
			G::SameLine();
			if (G::Button(T("Cancel"))) G::CloseCurrentPopup();
			G::EndPopup();
		}
	}

	void ControlCenter::DrawScriptCard(const Module& a_mod)
	{
		G::PushID(a_mod.id.c_str());
		bool        on = a_mod.enabled;
		const auto* onText = on ? T("On") : T("Off");
		Heading(NameOf(a_mod).c_str());
		G::SameLine(G::GetWindowContentRegionMaxX() - TextWidth(onText) - Em(2.6f));
		if (G::Checkbox((std::string(onText) + "###on").c_str(), &on)) Enable(a_mod, on);

		G::PushStyleColor(ImGuiCol_Text, kSoft);
		if (const auto about = AboutOf(a_mod); !about.empty()) G::TextWrapped("%s", Text(a_mod, about).c_str());
		if (const auto rest = a_mod.description.substr(std::min(AboutOf(a_mod).size(), a_mod.description.size())); !rest.empty()) {
			G::TextWrapped("%s", rest.substr(1).c_str());
		}
		G::PopStyleColor();
		if (Broken(a_mod)) {
			G::Spacing();
			G::TextColored(kBad, "%s", a_mod.active ? T("The new version has an error, the previous one still runs.") : T("Stopped because of an error."));
			const auto line = a_mod.lastError.substr(0, a_mod.lastError.find('\n'));
			G::TextWrapped("%s", line.c_str());
			if (G::IsItemHovered()) G::SetTooltip("%s", a_mod.lastError.c_str());
			if (G::Button(T("Try again"))) Emit("_spf_reload_module", { { "module_id", a_mod.id } });
		}
		G::Spacing();
		GroupChoice(a_mod);
		const auto version = std::format("{} {}", T("Version"), a_mod.version);
		G::SameLine(G::GetWindowContentRegionMaxX() - TextWidth(version.c_str()));
		G::TextDisabled("%s", version.c_str());
		G::Spacing();
		G::Separator();
		G::Spacing();

		bool settings = false;
		for (const auto& page : CustomUiManager::GetSingleton()->SnapshotByKind(SurfaceKind::kMcm)) {
			if (page.owner != a_mod.id) continue;
			if (std::exchange(settings, true)) {
				G::Spacing();
				Caption(Text(a_mod, page.title).c_str());
			}
			DrawPage(page);
		}
		if (!settings && !Broken(a_mod)) {
			G::TextDisabled("%s", a_mod.active ? T("This script has no settings.") : T("Turn the script on to see its settings."));
		}
		if (!a_mod.hotkeys.empty()) {
			G::Spacing();
			DrawScriptHotkeys(a_mod);
		}

		G::Spacing();
		G::Separator();
		G::Spacing();
		if (G::Button(T("Log"))) OpenModuleLog(a_mod.id);
		if (G::IsItemHovered()) G::SetTooltip("%s", T("What this module logged, the events it received and its errors"));
		G::SameLine();
		if (!a_mod.path.empty()) {
			if (G::Button(T("Edit the code"))) {
				ScriptEditor::Get().Open(a_mod.id, a_mod.path, a_mod.entry);
				if (G::InFramework()) SetOpen(true);  // the editor lives in our own window
			}
			Flow(BoxWidth(T("Save as a mod")));
			SaveAsMod(a_mod);
			Flow(Em(2.5f));
		}
		DrawScriptMenu(a_mod);
		G::PopID();
	}

	void ControlCenter::DrawPage(const SurfaceSpec& a_page)
	{
		G::PushID(a_page.id.c_str());
		DrawCustomWidgets(a_page, true, true);
		if (std::ranges::any_of(a_page.widgets, [](const WidgetSpec& w) { return w.kind == "checkbox" || w.kind.starts_with("slider") || w.kind == "combo" || w.kind == "input_text"; })) {
			G::Spacing();
			if (G::SmallButton(T("Back to defaults"))) Emit("_spf_page_reset", { { "surface_id", a_page.id } });
		}
		G::PopID();
	}

	void ControlCenter::DrawScriptGroup(const std::string& a_category, std::vector<const Module*> a_list, std::size_t a_total, bool a_filtered)
	{
		static std::map<std::string, bool> closed;
		std::size_t active = 0;
		for (const auto* mod : a_list) active += mod->active;
		std::ranges::sort(a_list, {}, [](const Module* m) { return Lower(NameOf(*m)); });

		G::PushID(a_category.c_str());
		auto&      shut = closed[a_category];
		const auto title = std::format("{}  {}/{}", CategoryText(a_category), active, a_total);
		G::Spacing();
		G::PushStyleColor(ImGuiCol_Text, kSoft);
		if (G::Selectable((title + "###head").c_str(), false, 0, ImVec2(G::GetContentRegionAvail().x - Em(2.2f), 0.0f))) shut = !shut;
		G::PopStyleColor();
		if (G::IsItemHovered()) G::SetTooltip("%s", T("Running / all. Click to fold the group."));
		if (const auto id = G::DropTarget("SPF_SCRIPT"); !id.empty()) MoveToGroup(id, a_category);
		G::SameLine();
		if (G::SmallButton("...")) G::OpenPopup("spf_group");
		if (G::BeginPopup("spf_group")) {
			if (G::Selectable(T("Enable all"))) std::ranges::for_each(a_list, [](const Module* m) { Enable(*m, true); });
			if (G::Selectable(T("Disable all"))) std::ranges::for_each(a_list, [](const Module* m) { Enable(*m, false); });
			if (!a_category.empty()) {
				G::Separator();
				if (G::Selectable(T("Up"))) Emit("_spf_category", { { "action", "up" }, { "name", a_category } });
				if (G::Selectable(T("Down"))) Emit("_spf_category", { { "action", "down" }, { "name", a_category } });
				static std::string whose;
				static char        name[48] = {};
				if (whose != a_category) {
					whose = a_category;
					std::snprintf(name, sizeof(name), "%s", CategoryText(a_category).c_str());
				}
				G::SetNextItemWidth(Em(10.0f));
				const bool enter = G::InputText("##name", name, sizeof(name), ImGuiInputTextFlags_EnterReturnsTrue);
				G::SameLine();
				if ((G::Button(T("Rename")) || enter) && name[0]) {
					Emit("_spf_category", { { "action", "rename" }, { "name", a_category }, { "new_name", std::string(name) } });
					G::CloseCurrentPopup();
				}
				if (G::Selectable(T("Remove the group"))) Emit("_spf_category", { { "action", "remove" }, { "name", a_category } });
				if (G::IsItemHovered()) G::SetTooltip("%s", T("Its scripts stay, without a group."));
			}
			G::EndPopup();
		}
		if (!shut || a_filtered) {
			if (a_list.empty()) {
				G::PushStyleColor(ImGuiCol_Text, kDim);
				G::TextWrapped("%s", T("Empty. Drag a script here, or choose this group on its card."));
				G::PopStyleColor();
			}
			for (const auto* mod : a_list) {
				const auto color = Broken(*mod) ? kBad : mod->active ? kGood : kDim;
				const auto below = Broken(*mod) ? std::string(T("Error")) : !mod->enabled ? std::string(T("Off")) : Text(*mod, AboutOf(*mod));
				if (Row(mod->id.c_str(), NameOf(*mod).c_str(), below.c_str(), color, mod->active || Broken(*mod), mod->id == selectedScript_)) selectedScript_ = mod->id;
				G::DragSource("SPF_SCRIPT", mod->id, NameOf(*mod).c_str());
				if (const auto id = G::DropTarget("SPF_SCRIPT"); !id.empty()) MoveToGroup(id, a_category);
				if (mod->id == selectedScript_ && std::exchange(scrollToScript_, false)) G::SetScrollHereY();
			}
		}
		G::PopID();
	}

	void ControlCenter::DrawScriptsTab()
	{
		const auto* telemetry = Runtime::RuntimeTelemetry::GetSingleton();
		const auto  mods = telemetry->GetModules();
		const auto  categories = telemetry->GetCategories();
		const auto  known = [&](const std::string& a_id) { return std::ranges::any_of(mods, [&](const Module& m) { return m.id == a_id; }); };
		// Pages of nobody: made from the console, or by a script that is gone.
		auto loose = CustomUiManager::GetSingleton()->SnapshotByKind(SurfaceKind::kMcm);
		std::erase_if(loose, [&](const SurfaceSpec& p) { return known(p.owner); });
		{
			std::scoped_lock lk(tabMutex_);
			if (!wantedScript_.empty()) {
				selectedScript_ = std::exchange(wantedScript_, {});
				scrollToScript_ = true;
			}
		}
		if (mods.empty()) {
			G::Spacing();
			G::TextWrapped("%s", T("There are no scripts yet. Install a mod with scripts, or ask your AI to write one: see the AI Assistant tab."));
			return;
		}
		const bool page = std::ranges::any_of(loose, [&](const SurfaceSpec& p) { return p.id == selectedScript_; });
		if (!known(selectedScript_) && !page) {
			const auto it = std::ranges::find_if(mods, [](const Module& m) { return m.active; });
			selectedScript_ = (it == mods.end() ? mods.front() : *it).id;
		}

		if (G::InFramework()) {  // our own window says it beside the tabs
			if (const auto trouble = Trouble(); !trouble.empty()) G::TextColored(kWarn, "%s", trouble.c_str());
		}
		static char filter[64] = {};
		if (G::BeginChild("SPFScriptList", ImVec2(std::clamp(G::GetContentRegionAvail().x * 0.33f, Em(13.0f), Em(20.0f)), 0.0f), true)) {
			G::SetNextItemWidth(-FLT_MIN);
			G::InputTextWithHint("##find", T("Find a script"), filter, sizeof(filter));
			static bool typeName = false;
			if (G::SmallButton(std::format("+ {}", T("New group")).c_str())) {
				G::OpenPopup("spf_new_group");
				typeName = true;
			}
			if (G::IsItemHovered()) G::SetTooltip("%s", T("Scripts are dragged from group to group with the mouse."));
			if (G::BeginPopup("spf_new_group")) {
				if (std::exchange(typeName, false)) G::SetKeyboardFocusHere();
				NewGroup({});
				G::EndPopup();
			}
			const auto wanted = Lower(filter);
			G::BeginChild("SPFScriptRows");  // the search and the button above stay in place
			std::size_t found = 0;
			std::vector<std::string> groups(categories.begin(), categories.end());
			groups.emplace_back();
			for (const auto& group : groups) {
				std::vector<const Module*> list;
				std::size_t                total = 0;
				for (const auto& mod : mods) {
					const bool filed = std::ranges::find(categories, mod.category) != categories.end();
					if ((filed ? mod.category : std::string{}) != group) continue;
					++total;
					if (wanted.empty() || Lower(NameOf(mod) + "\n" + mod.id + "\n" + mod.name + "\n" + Text(mod, AboutOf(mod))).contains(wanted)) list.push_back(&mod);
				}
				found += list.size();
				if (list.empty() && (!wanted.empty() || group.empty())) continue;  // a new group is empty, and must be seen
				DrawScriptGroup(group, std::move(list), total, !wanted.empty());
			}
			if (found == 0) G::TextDisabled("%s", T("Nothing found."));
			if (!loose.empty() && wanted.empty()) {
				G::Spacing();
				Caption(T("Other settings"));
				for (const auto& p : loose) {
					if (Row(p.id.c_str(), p.title.c_str(), p.owner.c_str(), kDim, true, p.id == selectedScript_)) selectedScript_ = p.id;
				}
			}
			G::EndChild();
		}
		G::EndChild();
		G::SameLine();
		G::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Em(1.0f), Em(0.8f)));
		if (G::BeginChild("SPFScriptCard", ImVec2(0.0f, 0.0f), true)) {
			for (const auto& mod : mods) {
				if (mod.id == selectedScript_) DrawScriptCard(mod);
			}
			for (const auto& p : loose) {
				if (p.id != selectedScript_) continue;
				Heading(p.title.c_str());
				G::Spacing();
				DrawPage(p);
			}
		}
		G::EndChild();
		G::PopStyleVar();
	}

	/// What a player wants to know first: does everything work. Empty when it does.
	std::string ControlCenter::Trouble() const
	{
		if (!Runtime::PythonRuntime::GetSingleton()->IsReady()) return T("Scripts are starting...");
		for (const auto& mod : Runtime::RuntimeTelemetry::GetSingleton()->GetModules()) {
			if (Broken(mod)) return std::format("{}: {}", T("Error"), NameOf(mod));
		}
		return {};
	}

	void ControlCenter::ShowTrouble()
	{
		for (const auto& mod : Runtime::RuntimeTelemetry::GetSingleton()->GetModules()) {
			if (Broken(mod)) return ShowTab("scripts", mod.id);
		}
		ShowTab("scripts", {});
	}

	void ControlCenter::DrawSettingsTab()
	{
		auto*      config = Core::ConfigManager::GetSingleton();
		const auto cfg = config->Get();
		const float right = Em(17.0f);
		G::Spacing();
		Caption(T("Appearance"));

		auto&       loc = Localization::Get();
		const auto& langs = loc.Languages();
		const auto  current = std::ranges::find(langs, loc.Code(), &Localization::Language::code);
		FormLabel(T("Language"), right);
		G::SetNextItemWidth(Em(12.0f));
		if (G::BeginCombo("##lang", current == langs.end() ? loc.Code().c_str() : current->name.c_str())) {
			for (const auto& l : langs) {
				if (G::Selectable(l.name.c_str(), l.code == loc.Code())) loc.RequestLanguage(l.code);
			}
			G::EndCombo();
		}
		if (G::IsItemHovered()) G::SetTooltip("%s", T("Interface language. Add your own: copy lang/en.json to lang/<code>.json and translate the values."));

		if (!G::InFramework()) {  // the other menu has a size of its own
			static constexpr std::array<std::pair<float, const char*>, 5> kSizes{ { { 0.85f, "85 %" }, { 1.0f, "100 %" }, { 1.15f, "115 %" }, { 1.3f, "130 %" }, { 1.5f, "150 %" } } };
			const auto now = std::ranges::min_element(kSizes, {}, [&](const auto& s) { return std::abs(s.first - cfg.uiScale); });
			FormLabel(T("Size of the menu"), right);
			G::SetNextItemWidth(Em(12.0f));
			if (G::BeginCombo("##size", now->second)) {
				for (const auto& [scale, label] : kSizes) {
					if (G::Selectable(label, scale == now->first)) config->SetUiScale(scale);
				}
				G::EndCombo();
			}
		}

		G::Spacing();
		Caption(T("Keys"));
		static HotkeyChoice choice;
		const HotkeyChoice  toggle{ cfg.uiToggleVk, cfg.uiToggleShift, cfg.uiToggleCtrl, cfg.uiToggleAlt };
		FormLabel(G::InFramework() ? T("Open the separate window") : T("Open this menu"), right);
		if (G::Button((FormatHotkeyCombo(toggle.vk, toggle.shift, toggle.ctrl, toggle.alt) + "###toggle").c_str())) {
			choice = toggle;
			G::OpenPopup("spf_toggle");
		}
		if (G::BeginPopup("spf_toggle")) {
			if (const int done = DrawHotkeyPicker(choice, toggle); done == 1) {
				config->SetUiToggle(choice.vk, choice.shift, choice.ctrl, choice.alt, true);
			} else if (done == 2) {
				const auto ini = config->ReadIniOnly();
				config->SetUiToggle(ini.uiToggleVk, ini.uiToggleShift, ini.uiToggleCtrl, ini.uiToggleAlt, false);
			}
			G::EndPopup();
		}
		const auto chat = AgentChat::Key();
		FormLabel(T("Write to the AI"), right);
		if (G::Button((FormatHotkeyCombo(chat.vk, chat.shift, chat.ctrl, chat.alt) + "###chat").c_str())) {
			choice = chat;
			G::OpenPopup("spf_chat");
		}
		if (G::BeginPopup("spf_chat")) {
			if (const int done = DrawHotkeyPicker(choice, chat)) AgentChat::SetKey(done == 1 ? choice : AgentChat::DefaultKey());
			G::EndPopup();
		}
		const auto talk = VoiceInput::Key();
		FormLabel(T("Talk to the AI (hold)"), right);
		if (G::Button((FormatHotkeyCombo(talk.vk, talk.shift, talk.ctrl, talk.alt) + "###talk").c_str())) {
			choice = talk;
			G::OpenPopup("spf_talk");
		}
		if (G::BeginPopup("spf_talk")) {
			if (const int done = DrawHotkeyPicker(choice, talk)) VoiceInput::SetKey(done == 1 ? choice : VoiceInput::DefaultKey());
			G::EndPopup();
		}
		for (const auto& mod : Runtime::RuntimeTelemetry::GetSingleton()->GetModules()) {
			for (const auto& hk : mod.hotkeys) {
				if (!mod.active) continue;
				G::PushID((mod.id + hk.orig).c_str());
				FormLabel(NameOf(mod).c_str(), right);
				if (G::Button(FormatHotkeyCombo(hk.vk, hk.shift, hk.ctrl, hk.alt).c_str())) ShowTab("scripts", mod.id);
				if (G::IsItemHovered()) G::SetTooltip("%s", T("Opens the script, change the key there."));
				if (HotkeyUses(hk.vk, hk.shift, hk.ctrl, hk.alt) > 1) {
					G::SameLine();
					G::TextColored(kWarn, "%s", T("Already used by another hotkey!"));
				}
				G::PopID();
			}
		}

		G::Spacing();
		Caption(T("Scripts"));
		if (G::Button(T("Restart all scripts"))) Runtime::PythonRuntime::GetSingleton()->RequestReloadAll();
		G::Spacing();
		G::TextDisabled("The Elder Python Scrolls %s", SPF_VERSION_STRING);
	}

	void ControlCenter::DrawPerformanceTab()
	{
		auto mods = Runtime::RuntimeTelemetry::GetSingleton()->GetModules();
		std::ranges::sort(mods, std::greater{}, &Module::totalMs);
		G::TextWrapped("%s", T("How long the scripts work. Python has a thread of its own, so a slow script delays other scripts, not the picture."));
		if (G::BeginTable("SPFPerformance", 7, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
			for (const auto* title : { T("ID"), T("Version"), T("Trust"), T("Calls / Err / TO"), T("Avg / Max ms"), T("Total, ms") }) G::TableSetupColumn(title);
			G::TableSetupColumn("##log");
			G::TableHeadersRow();
			for (const auto& mod : mods) {
				G::PushID(mod.id.c_str());
				G::TableNextRow();
				G::TableNextColumn();
				G::TextColored(mod.active ? kPlain : kDim, "%s", mod.id.c_str());
				G::TableNextColumn();
				G::TextUnformatted(mod.version.c_str());
				G::TableNextColumn();
				G::TextUnformatted(mod.trustLevel.c_str());
				G::TableNextColumn();
				G::TextColored(mod.errors || mod.timeouts ? kWarn : kPlain, "%llu / %llu / %llu", mod.calls, mod.errors, mod.timeouts);
				G::TableNextColumn();
				G::TextColored(mod.avgUs > 50000.0 ? kWarn : kPlain, "%.2f / %.1f", mod.avgUs / 1000.0, mod.maxUs / 1000.0);
				G::TableNextColumn();
				G::Text("%.0f", mod.totalMs);
				G::TableNextColumn();
				if (G::SmallButton(T("Log"))) OpenModuleLog(mod.id);
				G::PopID();
			}
			G::EndTable();
		}
		const auto mechanics = Runtime::RuntimeTelemetry::GetSingleton()->GetMechanics();
		if (mechanics.empty()) return;
		G::Spacing();
		G::Text(T("Registered Mechanics (%zu)"), mechanics.size());
		for (const auto& mechanic : mechanics) {
			G::PushID(mechanic.id.c_str());
			bool on = mechanic.enabled;
			if (G::Checkbox(std::format("{} ({})", mechanic.id, mechanic.owner).c_str(), &on)) Emit("_spf_toggle_mechanic", { { "mechanic_id", mechanic.id }, { "enable", on } });
			G::PopID();
		}
	}
}
