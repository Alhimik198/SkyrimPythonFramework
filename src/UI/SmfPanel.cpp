#include "UI/SmfPanel.h"

#include "Core/Config.h"
#include "Engine/EventBridge.h"
#include "Runtime/RuntimeTelemetry.h"
#include "UI/ControlCenter.h"
#include "UI/CustomUiManager.h"
#include "UI/Localization.h"
#include "UI/SmfGui.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>

// Everything here is drawn through SmfGui inside a ScopedFramework, i.e. with SKSE Menu Framework's
// own ImGui context. Actions go through the same synthetic events the Control Center uses.
namespace SPF::UI::SmfPanel
{
	namespace
	{
		namespace G = SmfGui;

		void Emit(const char* a_name, nlohmann::json a_payload)
		{
			Engine::EventBridge::GetSingleton()->EmitSyntheticEvent(a_name, "ui", std::move(a_payload));
		}

		void DrawPanelHint()
		{
			const auto cfg = Core::ConfigManager::GetSingleton()->Get();
			if (cfg.uiEnabled) {
				const auto combo = ControlCenter::FormatHotkeyCombo(cfg.uiToggleVk, cfg.uiToggleShift, cfg.uiToggleCtrl, cfg.uiToggleAlt);
				G::TextDisabled(T("Full control center (editor, events, diagnostics): %s"), combo.c_str());
			}
		}

		void __stdcall RenderModules()
		{
			G::ScopedFramework fw;
			auto       mods = Runtime::RuntimeTelemetry::GetSingleton()->GetModules();
			std::ranges::sort(mods, [](const auto& a, const auto& b) {
				return a.category != b.category ? a.category < b.category : a.id < b.id;
			});

			std::size_t active = 0;
			for (const auto& m : mods) active += m.active ? 1 : 0;
			G::Text(T("Python Modules: %zu (active %zu)"), mods.size(), active);
			DrawPanelHint();
			G::Separator();

			if (mods.empty()) {
				G::TextDisabled("%s", T("No modules found in Data/PythonScripts."));
				return;
			}

			constexpr int kFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp;
			if (!G::BeginTable("SPFSmfModules", 5, kFlags)) return;
			G::TableSetupColumn(T("On"), ImGuiTableColumnFlags_WidthFixed, 30.0f);
			G::TableSetupColumn(T("Module"));
			G::TableSetupColumn(T("Category"));
			G::TableSetupColumn(T("Status"));
			G::TableSetupColumn(T("Action"), ImGuiTableColumnFlags_WidthFixed, 80.0f);
			G::TableHeadersRow();

			for (const auto& mod : mods) {
				G::PushID(mod.id.c_str());
				G::TableNextRow();
				G::TableNextColumn();
				bool on = mod.enabled;
				if (G::Checkbox("##on", &on)) {
					Emit("_spf_module_enable", nlohmann::json{ { "module_id", mod.id }, { "enable", on } });
				}
				G::TableNextColumn();
				G::TextUnformatted(mod.name.empty() ? mod.id.c_str() : mod.name.c_str());
				if (G::IsItemHovered()) {
					G::SetTooltip("%s\n%s", mod.id.c_str(), mod.description.c_str());
				}
				G::TableNextColumn();
				G::TextUnformatted(mod.category.c_str());
				G::TableNextColumn();
				if (mod.quarantined) {
					G::TextColored(ImVec4(0.95f, 0.35f, 0.35f, 1.0f), "%s", T("Quarantined"));
					if (!mod.lastError.empty() && G::IsItemHovered()) {
						G::SetTooltip("%s", mod.lastError.c_str());
					}
				} else if (mod.active) {
					G::TextColored(ImVec4(0.4f, 0.9f, 0.4f, 1.0f), "%s", T("Active"));
				} else {
					G::TextDisabled("%s", mod.enabled ? T("Inactive") : T("Disabled"));
				}
				G::TableNextColumn();
				if (G::SmallButton(T("Reload"))) {
					Emit("_spf_reload_module", nlohmann::json{ { "module_id", mod.id } });
				}
				G::PopID();
			}
			G::EndTable();
		}

		void DrawWidgets(const SurfaceSpec& a_surface)
		{
			auto emitAction = [&](const WidgetSpec& a_w, nlohmann::json a_value) {
				CustomUiManager::GetSingleton()->UpdateWidgetValue(a_surface.id, a_w.id, a_value);
				Emit("ui_action", nlohmann::json{ { "surface_id", a_surface.id }, { "widget_id", a_w.id },
									  { "kind", a_w.kind }, { "owner", a_surface.owner }, { "value", std::move(a_value) } });
			};

			for (const auto& w : a_surface.widgets) {
				G::PushID(w.id.c_str());
				const char* label = !w.label.empty() ? w.label.c_str() : w.id.c_str();
				if (w.kind == "collapsing_header") {
					// The framework C API has no CollapsingHeader in our wrapper: show it as a section title.
					G::Spacing();
					G::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f), "%s", !w.label.empty() ? w.label.c_str() : w.text.c_str());
					G::Separator();
				} else if (w.kind == "separator") {
					G::Separator();
				} else if (w.kind == "spacing") {
					G::Spacing();
				} else if (w.kind == "same_line") {
					G::SameLine();
				} else if (w.kind == "text") {
					G::TextUnformatted(w.text.c_str());
				} else if (w.kind == "colored_text") {
					G::TextColored(ImVec4(w.color[0], w.color[1], w.color[2], w.color[3]), "%s", w.text.c_str());
				} else if (w.kind == "progress_bar") {
					G::Text("%s %.0f%%", w.overlayText.c_str(), std::clamp(w.floatVal, 0.0f, 1.0f) * 100.0f);
				} else if (w.kind == "button") {
					if (G::Button(label, ImVec2(w.width, w.height))) emitAction(w, true);
				} else if (w.kind == "checkbox") {
					bool v = w.boolVal;
					if (G::Checkbox(label, &v)) emitAction(w, v);
				} else if (w.kind == "slider_float") {
					float v = w.floatVal;
					if (w.width > 0.0f) G::SetNextItemWidth(w.width);
					if (G::SliderFloat(label, &v, w.minVal, w.maxVal, w.format.empty() ? "%.2f" : w.format.c_str())) emitAction(w, v);
				} else if (w.kind == "slider_int") {
					int v = w.intVal;
					if (w.width > 0.0f) G::SetNextItemWidth(w.width);
					if (G::SliderInt(label, &v, static_cast<int>(w.minVal), static_cast<int>(w.maxVal))) emitAction(w, v);
				} else if (w.kind == "input_text") {
					std::array<char, 512> buf{};
					std::snprintf(buf.data(), buf.size(), "%s", w.text.c_str());
					if (w.width > 0.0f) G::SetNextItemWidth(w.width);
					if (G::InputTextWithHint(label, "", buf.data(), buf.size())) emitAction(w, std::string(buf.data()));
				} else if (w.kind == "combo" && !w.options.empty()) {
					const int idx = std::clamp(w.intVal, 0, static_cast<int>(w.options.size()) - 1);
					if (w.width > 0.0f) G::SetNextItemWidth(w.width);
					if (G::BeginCombo(label, w.options[static_cast<std::size_t>(idx)].c_str())) {
						for (int i = 0; i < static_cast<int>(w.options.size()); ++i) {
							if (G::Selectable(w.options[static_cast<std::size_t>(i)].c_str(), i == idx)) emitAction(w, i);
						}
						G::EndCombo();
					}
				}
				G::PopID();
			}
		}

		std::string g_selectedPage;  // touched only from the framework's render thread

		void __stdcall RenderSettings()
		{
			G::ScopedFramework fw;
			const auto pages = CustomUiManager::GetSingleton()->SnapshotByKind(SurfaceKind::kMcm);
			if (pages.empty()) {
				G::TextDisabled("%s", T("No Python MCM pages registered. Use spf.McmPage(...) in a script module."));
				return;
			}
			const auto sel = std::ranges::find_if(pages, [](const auto& p) { return p.id == g_selectedPage; });
			const auto& page = sel != pages.end() ? *sel : pages.front();
			g_selectedPage = page.id;

			if (G::BeginCombo(T("Page"), page.title.c_str())) {
				for (const auto& p : pages) {
					G::PushID(p.id.c_str());
					if (G::Selectable(p.title.c_str(), p.id == page.id)) g_selectedPage = p.id;
					G::PopID();
				}
				G::EndCombo();
			}
			if (!page.owner.empty()) {
				G::SameLine();
				G::TextDisabled("[%s]", page.owner.c_str());
			}
			G::Separator();
			DrawWidgets(page);
		}
	}

	bool Register()
	{
		if (!SmfGui::FrameworkLoaded()) {
			logger::info("[SMF] SKSE Menu Framework not found; using the built-in control center only.");
			return false;
		}
		SmfGui::RegisterSection("Python Scrolls/Modules", &RenderModules);
		SmfGui::RegisterSection("Python Scrolls/Script Settings", &RenderSettings);
		return true;
	}
}
