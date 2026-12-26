#pragma once

#include <imgui.h>

#include <cstddef>
#include <string>

// Widgets used by the settings panel. Each call goes either to our own Dear ImGui (the Ctrl+F10 window)
// or, while drawing inside SKSE Menu Framework, to the framework's ImGui through its exported C API
// (resolved at runtime, so the plugin still works when the framework is not installed).
namespace SPF::UI::SmfGui
{
    // ---- SKSE Menu Framework
    bool FrameworkLoaded() noexcept;          // SKSEMenuFramework.dll is in the process and has the exports we need
    bool RegisterSection(const char* a_path, void(__stdcall* a_render)());
    bool FrameworkPanelShown() noexcept;      // our section was drawn in the last half second
    void MarkFrameworkPanelShown() noexcept;

    struct ScopedFramework  // routes every call below to the framework while alive
    {
        ScopedFramework() noexcept;
        ~ScopedFramework() noexcept;
    };
    bool InFramework() noexcept;

    // ---- widgets (same meaning and defaults as Dear ImGui)
    void   Text(const char* a_fmt, ...);
    void   TextColored(const ImVec4& a_col, const char* a_fmt, ...);
    void   TextWrapped(const char* a_fmt, ...);
    void   TextDisabled(const char* a_fmt, ...);
    void   TextUnformatted(const char* a_text, const char* a_end = nullptr);
    void   SetTooltip(const char* a_fmt, ...);
    bool   Checkbox(const char* a_label, bool* a_v);
    bool   SliderFloat(const char* a_label, float* a_v, float a_min, float a_max, const char* a_fmt = "%.3f", ImGuiSliderFlags a_flags = 0);
    bool   SliderInt(const char* a_label, int* a_v, int a_min, int a_max, const char* a_fmt = "%d", ImGuiSliderFlags a_flags = 0);
    bool   InputFloat(const char* a_label, float* a_v, float a_step = 0.0f, float a_stepFast = 0.0f, const char* a_fmt = "%.3f", ImGuiInputTextFlags a_flags = 0);
    bool   InputTextWithHint(const char* a_label, const char* a_hint, char* a_buf, std::size_t a_size, ImGuiInputTextFlags a_flags = 0);
    bool   Combo(const char* a_label, int* a_cur, const char* const a_items[], int a_count, int a_maxHeight = -1);
    bool   BeginCombo(const char* a_label, const char* a_preview, ImGuiComboFlags a_flags = 0);
    void   EndCombo();
    bool   Selectable(const char* a_label, bool a_selected = false, ImGuiSelectableFlags a_flags = 0, const ImVec2& a_size = ImVec2(0, 0));
    bool   Button(const char* a_label, const ImVec2& a_size = ImVec2(0, 0));
    bool   SmallButton(const char* a_label);
    void   SameLine(float a_offset = 0.0f, float a_spacing = -1.0f);
    void   Separator();
    void   Spacing();
    void   AlignTextToFramePadding();
    void   SetNextItemWidth(float a_w);
    ImVec2 GetContentRegionAvail();
    float  GetCursorPosX();
    float  GetWindowContentRegionMaxX();
    bool   IsItemHovered(ImGuiHoveredFlags a_flags = 0);
    void   BeginDisabled(bool a_disabled = true);
    void   EndDisabled();
    void   PushID(const char* a_id);
    void   PushID(int a_id);
    void   PopID();
    void   PushStyleColor(ImGuiCol a_idx, const ImVec4& a_col);
    void   PopStyleColor(int a_count = 1);
    void   PushStyleVar(ImGuiStyleVar a_idx, float a_v);
    void   PushStyleVar(ImGuiStyleVar a_idx, const ImVec2& a_v);
    void   PopStyleVar(int a_count = 1);
    void   PushTextWrapPos(float a_x = 0.0f);
    void   PopTextWrapPos();
    bool   BeginTooltip();
    void   EndTooltip();
    bool   BeginTabBar(const char* a_id, ImGuiTabBarFlags a_flags = 0);
    void   EndTabBar();
    bool   BeginTabItem(const char* a_label, bool* a_open = nullptr, ImGuiTabItemFlags a_flags = 0);
    void   EndTabItem();
    bool   BeginChild(const char* a_id, const ImVec2& a_size = ImVec2(0, 0), ImGuiChildFlags a_childFlags = 0, ImGuiWindowFlags a_flags = 0);
    void   EndChild();
    bool   BeginTable(const char* a_id, int a_cols, ImGuiTableFlags a_flags = 0, const ImVec2& a_outer = ImVec2(0, 0), float a_inner = 0.0f);
    void   EndTable();
    void   TableNextRow(ImGuiTableRowFlags a_flags = 0, float a_minH = 0.0f);
    bool   TableNextColumn();
    void   TableSetupColumn(const char* a_label, ImGuiTableColumnFlags a_flags = 0, float a_w = 0.0f, ImGuiID a_id = 0);
    void   TableSetupScrollFreeze(int a_cols, int a_rows);
    void   TableHeadersRow();
    void   OpenPopup(const char* a_id, ImGuiPopupFlags a_flags = 0);
    bool   BeginPopup(const char* a_id, ImGuiWindowFlags a_flags = 0);
    bool   BeginPopupModal(const char* a_name, bool* a_open = nullptr, ImGuiWindowFlags a_flags = 0);
    void   EndPopup();
    void   CloseCurrentPopup();
    void   SetNextWindowSize(const ImVec2& a_size, ImGuiCond a_cond = 0);
    bool   InputText(const char* a_label, char* a_buf, std::size_t a_size, ImGuiInputTextFlags a_flags = 0);
    bool   CollapsingHeader(const char* a_label, ImGuiTreeNodeFlags a_flags = 0);
    void   BulletText(const char* a_fmt, ...);
    void   Indent(float a_w = 0.0f);
    void   Unindent(float a_w = 0.0f);
    void   SetKeyboardFocusHere(int a_offset = 0);
    void   SetItemDefaultFocus();
    void   SetCursorPosX(float a_x);
    float  GetScrollY();
    float  GetScrollMaxY();
    void   SetScrollHereY(float a_ratio = 0.5f);
    void   SetClipboardText(const char* a_text);
    float  GetFontSize();
    ImVec2 CalcTextSize(const char* a_text);  // what follows ## does not count
    void   SetWindowFontScale(float a_scale);
    ImVec2 GetCursorScreenPos();

    // ---- drawing over the last item, in the window's own list
    void DrawDot(const ImVec2& a_center, float a_radius, const ImVec4& a_col);
    void DrawLabel(const ImVec2& a_at, const ImVec2& a_end, const ImVec4& a_col, const char* a_text);  // cut at a_end

    // ---- drag and drop of a line of text
    void        DragSource(const char* a_kind, const std::string& a_what, const char* a_label);  // after the item
    std::string DropTarget(const char* a_kind);  // after the item; what was dropped on it, or empty

    void   ProgressBar(float a_frac, const ImVec2& a_size = ImVec2(-FLT_MIN, 0), const char* a_overlay = nullptr);
}
