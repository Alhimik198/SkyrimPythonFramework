#include "UI/SmfGui.h"

#include <Windows.h>

#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>

// Calls into SKSE Menu Framework go through the C API it exports (cimgui names). Nothing is linked:
// the exports are looked up when the framework is found, so the plugin loads fine without it.
// The framework is built with Dear ImGui 1.90.x; the few enum values that moved since then are remapped below.

namespace SPF::UI::SmfGui
{
    namespace
    {
        using Vec2 = ImVec2;
        using Vec4 = ImVec4;

        struct Api
        {
            void (*AddSectionItem)(const char*, void(__stdcall*)()){};
            const char* (*GetVersion)(){};
            void (*TextUnformatted)(const char*, const char*){};
            void (*Text)(const char*, ...){};
            void (*TextWrapped)(const char*, ...){};
            void (*TextDisabled)(const char*, ...){};
            void (*SetTooltip)(const char*, ...){};
            bool (*Checkbox)(const char*, bool*){};
            bool (*SliderFloat)(const char*, float*, float, float, const char*, int){};
            bool (*SliderInt)(const char*, int*, int, int, const char*, int){};
            bool (*InputFloat)(const char*, float*, float, float, const char*, int){};
            bool (*InputTextWithHint)(const char*, const char*, char*, std::size_t, int, void*, void*){};
            bool (*Combo)(const char*, int*, const char* const[], int, int){};
            bool (*BeginCombo)(const char*, const char*, int){};
            void (*EndCombo)(){};
            bool (*Selectable)(const char*, bool, int, Vec2){};
            bool (*Button)(const char*, Vec2){};
            bool (*SmallButton)(const char*){};
            void (*SameLine)(float, float){};
            void (*Separator)(){};
            void (*Spacing)(){};
            void (*AlignTextToFramePadding)(){};
            void (*SetNextItemWidth)(float){};
            void (*GetContentRegionAvail)(Vec2*){};
            float (*GetCursorPosX)(){};
            void (*GetWindowContentRegionMax)(Vec2*){};
            bool (*IsItemHovered)(int){};
            void (*BeginDisabled)(bool){};
            void (*EndDisabled)(){};
            void (*PushIDStr)(const char*){};
            void (*PushIDInt)(int){};
            void (*PopID)(){};
            void (*PushStyleColor)(int, Vec4){};
            void (*PopStyleColor)(int){};
            void (*PushStyleVarF)(int, float){};
            void (*PushStyleVarV)(int, Vec2){};
            void (*PopStyleVar)(int){};
            void (*PushTextWrapPos)(float){};
            void (*PopTextWrapPos)(){};
            bool (*BeginTooltip)(){};
            void (*EndTooltip)(){};
            bool (*BeginTabBar)(const char*, int){};
            void (*EndTabBar)(){};
            bool (*BeginTabItem)(const char*, bool*, int){};
            void (*EndTabItem)(){};
            bool (*BeginChild)(const char*, Vec2, int, int){};
            void (*EndChild)(){};
            bool (*BeginTable)(const char*, int, int, Vec2, float){};
            void (*EndTable)(){};
            void (*TableNextRow)(int, float){};
            bool (*TableNextColumn)(){};
            void (*TableSetupColumn)(const char*, int, float, ImGuiID){};
            void (*TableSetupScrollFreeze)(int, int){};
            void (*TableHeadersRow)(){};
            void (*OpenPopup)(const char*, int){};
            bool (*BeginPopup)(const char*, int){};
            bool (*BeginPopupModal)(const char*, bool*, int){};
            void (*EndPopup)(){};
            void (*CloseCurrentPopup)(){};
            void (*SetNextWindowSize)(Vec2, int){};
            bool (*InputText)(const char*, char*, std::size_t, int, void*, void*){};
            bool (*CollapsingHeader)(const char*, int){};
            void (*BulletText)(const char*, ...){};
            void (*Indent)(float){};
            void (*Unindent)(float){};
            void (*SetKeyboardFocusHere)(int){};
            void (*SetItemDefaultFocus)(){};
            void (*SetCursorPosX)(float){};
            float (*GetScrollY)(){};
            float (*GetScrollMaxY)(){};
            void (*SetScrollHereY)(float){};
            void (*SetClipboardText)(const char*){};
            void (*ProgressBar)(float, Vec2, const char*){};
            float (*GetFontSize)(){};
            void (*CalcTextSize)(Vec2*, const char*, const char*, bool, float){};
            void (*SetWindowFontScale)(float){};
            void (*GetCursorScreenPos)(Vec2*){};
            void* (*GetWindowDrawList)(){};
            void (*AddCircleFilled)(void*, Vec2, float, ImU32, int){};
            void (*AddText)(void*, Vec2, ImU32, const char*, const char*){};
            void (*PushClipRect)(void*, Vec2, Vec2, bool){};
            void (*PopClipRect)(void*){};
            bool (*BeginDragDropSource)(int){};
            bool (*SetDragDropPayload)(const char*, const void*, std::size_t, int){};
            void (*EndDragDropSource)(){};
            bool (*BeginDragDropTarget)(){};
            const ImGuiPayload* (*AcceptDragDropPayload)(const char*, int){};
            void (*EndDragDropTarget)(){};
        };

        Api               g_api{};
        bool              g_tried = false;
        bool              g_ok = false;
        bool              g_colorShift = false;  // their ImGuiCol has no CheckboxSelectedBg
        bool              g_oldInputFlags = false;  // before 1.90.8
        thread_local int  g_depth = 0;
        std::atomic<long long> g_shownAt{ 0 };

        template <class T>
        bool Resolve(HMODULE a_mod, T& a_out, const char* a_name)
        {
            a_out = reinterpret_cast<T>(::GetProcAddress(a_mod, a_name));
            if (!a_out) {
                SKSE::log::warn("[MenuFramework] export {} not found", a_name);
            }
            return a_out != nullptr;
        }

        bool Fw() noexcept { return g_depth > 0 && g_ok; }

        int MapCol(ImGuiCol a_idx) noexcept
        {
            return g_colorShift && a_idx > ImGuiCol_CheckMark ? a_idx - 1 : a_idx;
        }

        // ImGui 1.90.8 reordered these flags: EnterReturnsTrue was 1<<5, then 1<<6 as here. A wrong one
        // makes a field answer to every letter. In older versions nothing else that is passed here is known.
        int MapInputFlags(ImGuiInputTextFlags a_flags) noexcept
        {
            if (!g_oldInputFlags) return a_flags;
            return a_flags & ImGuiInputTextFlags_EnterReturnsTrue ? 1 << 5 : 0;
        }

        long long NowMs() noexcept
        {
            return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        // printf-style text is formatted here, then handed over as plain text
        thread_local char g_buf[2048];
        const char* Format(const char* a_fmt, va_list a_args)
        {
            std::vsnprintf(g_buf, sizeof(g_buf), a_fmt, a_args);
            return g_buf;
        }
    }

    bool FrameworkLoaded() noexcept
    {
        if (g_tried) {
            return g_ok;
        }
        g_tried = true;
        HMODULE m = ::GetModuleHandleW(L"SKSEMenuFramework.dll");
        if (!m) {
            return false;
        }
        bool ok = true;
        auto& a = g_api;
        ok &= Resolve(m, a.AddSectionItem, "AddSectionItem");
        ok &= Resolve(m, a.GetVersion, "igGetVersion");
        ok &= Resolve(m, a.TextUnformatted, "igTextUnformatted");
        ok &= Resolve(m, a.Text, "igText");
        ok &= Resolve(m, a.TextWrapped, "igTextWrapped");
        ok &= Resolve(m, a.TextDisabled, "igTextDisabled");
        ok &= Resolve(m, a.SetTooltip, "igSetTooltip");
        ok &= Resolve(m, a.Checkbox, "igCheckbox");
        ok &= Resolve(m, a.SliderFloat, "igSliderFloat");
        ok &= Resolve(m, a.SliderInt, "igSliderInt");
        ok &= Resolve(m, a.InputFloat, "igInputFloat");
        ok &= Resolve(m, a.InputTextWithHint, "igInputTextWithHint");
        ok &= Resolve(m, a.Combo, "igCombo_Str_arr");
        ok &= Resolve(m, a.BeginCombo, "igBeginCombo");
        ok &= Resolve(m, a.EndCombo, "igEndCombo");
        ok &= Resolve(m, a.Selectable, "igSelectable_Bool");
        ok &= Resolve(m, a.Button, "igButton");
        ok &= Resolve(m, a.SmallButton, "igSmallButton");
        ok &= Resolve(m, a.SameLine, "igSameLine");
        ok &= Resolve(m, a.Separator, "igSeparator");
        ok &= Resolve(m, a.Spacing, "igSpacing");
        ok &= Resolve(m, a.AlignTextToFramePadding, "igAlignTextToFramePadding");
        ok &= Resolve(m, a.SetNextItemWidth, "igSetNextItemWidth");
        ok &= Resolve(m, a.GetContentRegionAvail, "igGetContentRegionAvail");
        ok &= Resolve(m, a.GetCursorPosX, "igGetCursorPosX");
        ok &= Resolve(m, a.GetWindowContentRegionMax, "igGetWindowContentRegionMax");
        ok &= Resolve(m, a.IsItemHovered, "igIsItemHovered");
        ok &= Resolve(m, a.BeginDisabled, "igBeginDisabled");
        ok &= Resolve(m, a.EndDisabled, "igEndDisabled");
        ok &= Resolve(m, a.PushIDStr, "igPushID_Str");
        ok &= Resolve(m, a.PushIDInt, "igPushID_Int");
        ok &= Resolve(m, a.PopID, "igPopID");
        ok &= Resolve(m, a.PushStyleColor, "igPushStyleColor_Vec4");
        ok &= Resolve(m, a.PopStyleColor, "igPopStyleColor");
        ok &= Resolve(m, a.PushStyleVarF, "igPushStyleVar_Float");
        ok &= Resolve(m, a.PushStyleVarV, "igPushStyleVar_Vec2");
        ok &= Resolve(m, a.PopStyleVar, "igPopStyleVar");
        ok &= Resolve(m, a.PushTextWrapPos, "igPushTextWrapPos");
        ok &= Resolve(m, a.PopTextWrapPos, "igPopTextWrapPos");
        ok &= Resolve(m, a.BeginTooltip, "igBeginTooltip");
        ok &= Resolve(m, a.EndTooltip, "igEndTooltip");
        ok &= Resolve(m, a.BeginTabBar, "igBeginTabBar");
        ok &= Resolve(m, a.EndTabBar, "igEndTabBar");
        ok &= Resolve(m, a.BeginTabItem, "igBeginTabItem");
        ok &= Resolve(m, a.EndTabItem, "igEndTabItem");
        ok &= Resolve(m, a.BeginChild, "igBeginChild_Str");
        ok &= Resolve(m, a.EndChild, "igEndChild");
        ok &= Resolve(m, a.BeginTable, "igBeginTable");
        ok &= Resolve(m, a.EndTable, "igEndTable");
        ok &= Resolve(m, a.TableNextRow, "igTableNextRow");
        ok &= Resolve(m, a.TableNextColumn, "igTableNextColumn");
        ok &= Resolve(m, a.TableSetupColumn, "igTableSetupColumn");
        ok &= Resolve(m, a.TableSetupScrollFreeze, "igTableSetupScrollFreeze");
        ok &= Resolve(m, a.TableHeadersRow, "igTableHeadersRow");
        ok &= Resolve(m, a.OpenPopup, "igOpenPopup_Str");
        ok &= Resolve(m, a.BeginPopup, "igBeginPopup");
        ok &= Resolve(m, a.BeginPopupModal, "igBeginPopupModal");
        ok &= Resolve(m, a.EndPopup, "igEndPopup");
        ok &= Resolve(m, a.CloseCurrentPopup, "igCloseCurrentPopup");
        ok &= Resolve(m, a.SetNextWindowSize, "igSetNextWindowSize");
        ok &= Resolve(m, a.InputText, "igInputText");
        ok &= Resolve(m, a.CollapsingHeader, "igCollapsingHeader_TreeNodeFlags");
        ok &= Resolve(m, a.BulletText, "igBulletText");
        ok &= Resolve(m, a.Indent, "igIndent");
        ok &= Resolve(m, a.Unindent, "igUnindent");
        ok &= Resolve(m, a.SetKeyboardFocusHere, "igSetKeyboardFocusHere");
        ok &= Resolve(m, a.SetItemDefaultFocus, "igSetItemDefaultFocus");
        ok &= Resolve(m, a.SetCursorPosX, "igSetCursorPosX");
        ok &= Resolve(m, a.GetScrollY, "igGetScrollY");
        ok &= Resolve(m, a.GetScrollMaxY, "igGetScrollMaxY");
        ok &= Resolve(m, a.SetScrollHereY, "igSetScrollHereY");
        ok &= Resolve(m, a.SetClipboardText, "igSetClipboardText");
        ok &= Resolve(m, a.ProgressBar, "igProgressBar");
        ok &= Resolve(m, a.GetFontSize, "igGetFontSize");
        ok &= Resolve(m, a.CalcTextSize, "igCalcTextSize");
        ok &= Resolve(m, a.SetWindowFontScale, "igSetWindowFontScale");
        ok &= Resolve(m, a.GetCursorScreenPos, "igGetCursorScreenPos");
        ok &= Resolve(m, a.GetWindowDrawList, "igGetWindowDrawList");
        ok &= Resolve(m, a.AddCircleFilled, "ImDrawList_AddCircleFilled");
        ok &= Resolve(m, a.AddText, "ImDrawList_AddText_Vec2");
        ok &= Resolve(m, a.PushClipRect, "ImDrawList_PushClipRect");
        ok &= Resolve(m, a.PopClipRect, "ImDrawList_PopClipRect");
        ok &= Resolve(m, a.BeginDragDropSource, "igBeginDragDropSource");
        ok &= Resolve(m, a.SetDragDropPayload, "igSetDragDropPayload");
        ok &= Resolve(m, a.EndDragDropSource, "igEndDragDropSource");
        ok &= Resolve(m, a.BeginDragDropTarget, "igBeginDragDropTarget");
        ok &= Resolve(m, a.AcceptDragDropPayload, "igAcceptDragDropPayload");
        ok &= Resolve(m, a.EndDragDropTarget, "igEndDragDropTarget");
        if (!ok) {
            SKSE::log::warn("[MenuFramework] found, but some exports are missing: using our own window only");
            return false;
        }
        const char* ver = a.GetVersion();
        // CheckboxSelectedBg was added to ImGuiCol in our (newer) ImGui; older ones are one slot lower after CheckMark
        int major = 0, minor = 0, patch = 0;
        g_oldInputFlags = ver && std::sscanf(ver, "%d.%d.%d", &major, &minor, &patch) == 3 && major * 10000 + minor * 100 + patch < 19008;
        g_colorShift = ver && std::strncmp(ver, "1.9", 3) == 0 && ver[3] >= '0' && ver[3] <= '2' && ver[4] == '.';
        SKSE::log::info("[MenuFramework] found (ImGui {}), ours {}{}", ver ? ver : "?", IMGUI_VERSION, g_colorShift ? ", color ids remapped" : "");
        g_ok = true;
        return true;
    }

    bool RegisterSection(const char* a_path, void(__stdcall* a_render)())
    {
        if (!FrameworkLoaded()) {
            return false;
        }
        g_api.AddSectionItem(a_path, a_render);
        SKSE::log::info("[MenuFramework] section '{}' added", a_path);
        return true;
    }

    bool FrameworkPanelShown() noexcept { return NowMs() - g_shownAt.load(std::memory_order_relaxed) < 500; }
    void MarkFrameworkPanelShown() noexcept { g_shownAt.store(NowMs(), std::memory_order_relaxed); }

    ScopedFramework::ScopedFramework() noexcept { ++g_depth; }
    ScopedFramework::~ScopedFramework() noexcept { --g_depth; }
    bool InFramework() noexcept { return Fw(); }

    // ------------------------------------------------------------------ widgets

    void Text(const char* a_fmt, ...)
    {
        va_list args;
        va_start(args, a_fmt);
        const char* s = Format(a_fmt, args);
        va_end(args);
        Fw() ? g_api.TextUnformatted(s, nullptr) : ImGui::TextUnformatted(s);
    }

    void TextColored(const ImVec4& a_col, const char* a_fmt, ...)
    {
        va_list args;
        va_start(args, a_fmt);
        const char* s = Format(a_fmt, args);
        va_end(args);
        PushStyleColor(ImGuiCol_Text, a_col);
        TextUnformatted(s);
        PopStyleColor();
    }

    void TextWrapped(const char* a_fmt, ...)
    {
        va_list args;
        va_start(args, a_fmt);
        const char* s = Format(a_fmt, args);
        va_end(args);
        Fw() ? g_api.TextWrapped("%s", s) : ImGui::TextWrapped("%s", s);
    }

    void TextDisabled(const char* a_fmt, ...)
    {
        va_list args;
        va_start(args, a_fmt);
        const char* s = Format(a_fmt, args);
        va_end(args);
        Fw() ? g_api.TextDisabled("%s", s) : ImGui::TextDisabled("%s", s);
    }

    void SetTooltip(const char* a_fmt, ...)
    {
        va_list args;
        va_start(args, a_fmt);
        const char* s = Format(a_fmt, args);
        va_end(args);
        Fw() ? g_api.SetTooltip("%s", s) : ImGui::SetTooltip("%s", s);
    }

    void TextUnformatted(const char* a_text, const char* a_end) { Fw() ? g_api.TextUnformatted(a_text, a_end) : ImGui::TextUnformatted(a_text, a_end); }
    bool Checkbox(const char* a_label, bool* a_v) { return Fw() ? g_api.Checkbox(a_label, a_v) : ImGui::Checkbox(a_label, a_v); }
    bool SliderFloat(const char* a_label, float* a_v, float a_min, float a_max, const char* a_fmt, ImGuiSliderFlags a_flags)
    {
        return Fw() ? g_api.SliderFloat(a_label, a_v, a_min, a_max, a_fmt, a_flags) : ImGui::SliderFloat(a_label, a_v, a_min, a_max, a_fmt, a_flags);
    }
    bool SliderInt(const char* a_label, int* a_v, int a_min, int a_max, const char* a_fmt, ImGuiSliderFlags a_flags)
    {
        return Fw() ? g_api.SliderInt(a_label, a_v, a_min, a_max, a_fmt, a_flags) : ImGui::SliderInt(a_label, a_v, a_min, a_max, a_fmt, a_flags);
    }
    bool InputFloat(const char* a_label, float* a_v, float a_step, float a_stepFast, const char* a_fmt, ImGuiInputTextFlags a_flags)
    {
        return Fw() ? g_api.InputFloat(a_label, a_v, a_step, a_stepFast, a_fmt, a_flags) : ImGui::InputFloat(a_label, a_v, a_step, a_stepFast, a_fmt, a_flags);
    }
    bool InputTextWithHint(const char* a_label, const char* a_hint, char* a_buf, std::size_t a_size, ImGuiInputTextFlags a_flags)
    {
        return Fw() ? g_api.InputTextWithHint(a_label, a_hint, a_buf, a_size, MapInputFlags(a_flags), nullptr, nullptr) : ImGui::InputTextWithHint(a_label, a_hint, a_buf, a_size, a_flags);
    }
    bool Combo(const char* a_label, int* a_cur, const char* const a_items[], int a_count, int a_maxHeight)
    {
        return Fw() ? g_api.Combo(a_label, a_cur, a_items, a_count, a_maxHeight) : ImGui::Combo(a_label, a_cur, a_items, a_count, a_maxHeight);
    }
    bool BeginCombo(const char* a_label, const char* a_preview, ImGuiComboFlags a_flags) { return Fw() ? g_api.BeginCombo(a_label, a_preview, a_flags) : ImGui::BeginCombo(a_label, a_preview, a_flags); }
    void EndCombo() { Fw() ? g_api.EndCombo() : ImGui::EndCombo(); }
    bool Selectable(const char* a_label, bool a_selected, ImGuiSelectableFlags a_flags, const ImVec2& a_size)
    {
        return Fw() ? g_api.Selectable(a_label, a_selected, a_flags, a_size) : ImGui::Selectable(a_label, a_selected, a_flags, a_size);
    }
    bool Button(const char* a_label, const ImVec2& a_size) { return Fw() ? g_api.Button(a_label, a_size) : ImGui::Button(a_label, a_size); }
    bool SmallButton(const char* a_label) { return Fw() ? g_api.SmallButton(a_label) : ImGui::SmallButton(a_label); }
    void SameLine(float a_offset, float a_spacing) { Fw() ? g_api.SameLine(a_offset, a_spacing) : ImGui::SameLine(a_offset, a_spacing); }
    void Separator() { Fw() ? g_api.Separator() : ImGui::Separator(); }
    void Spacing() { Fw() ? g_api.Spacing() : ImGui::Spacing(); }
    void AlignTextToFramePadding() { Fw() ? g_api.AlignTextToFramePadding() : ImGui::AlignTextToFramePadding(); }
    void SetNextItemWidth(float a_w) { Fw() ? g_api.SetNextItemWidth(a_w) : ImGui::SetNextItemWidth(a_w); }
    ImVec2 GetContentRegionAvail()
    {
        if (Fw()) {
            ImVec2 v{};
            g_api.GetContentRegionAvail(&v);
            return v;
        }
        return ImGui::GetContentRegionAvail();
    }
    float GetCursorPosX() { return Fw() ? g_api.GetCursorPosX() : ImGui::GetCursorPosX(); }
    float GetWindowContentRegionMaxX()
    {
        if (Fw()) {
            ImVec2 v{};
            g_api.GetWindowContentRegionMax(&v);
            return v.x;
        }
        return ImGui::GetWindowContentRegionMax().x;
    }
    bool IsItemHovered(ImGuiHoveredFlags a_flags) { return Fw() ? g_api.IsItemHovered(a_flags) : ImGui::IsItemHovered(a_flags); }
    void BeginDisabled(bool a_disabled) { Fw() ? g_api.BeginDisabled(a_disabled) : ImGui::BeginDisabled(a_disabled); }
    void EndDisabled() { Fw() ? g_api.EndDisabled() : ImGui::EndDisabled(); }
    void PushID(const char* a_id) { Fw() ? g_api.PushIDStr(a_id) : ImGui::PushID(a_id); }
    void PushID(int a_id) { Fw() ? g_api.PushIDInt(a_id) : ImGui::PushID(a_id); }
    void PopID() { Fw() ? g_api.PopID() : ImGui::PopID(); }
    void PushStyleColor(ImGuiCol a_idx, const ImVec4& a_col) { Fw() ? g_api.PushStyleColor(MapCol(a_idx), a_col) : ImGui::PushStyleColor(a_idx, a_col); }
    void PopStyleColor(int a_count) { Fw() ? g_api.PopStyleColor(a_count) : ImGui::PopStyleColor(a_count); }
    void PushStyleVar(ImGuiStyleVar a_idx, float a_v) { Fw() ? g_api.PushStyleVarF(a_idx, a_v) : ImGui::PushStyleVar(a_idx, a_v); }
    void PushStyleVar(ImGuiStyleVar a_idx, const ImVec2& a_v) { Fw() ? g_api.PushStyleVarV(a_idx, a_v) : ImGui::PushStyleVar(a_idx, a_v); }
    void PopStyleVar(int a_count) { Fw() ? g_api.PopStyleVar(a_count) : ImGui::PopStyleVar(a_count); }
    void PushTextWrapPos(float a_x) { Fw() ? g_api.PushTextWrapPos(a_x) : ImGui::PushTextWrapPos(a_x); }
    void PopTextWrapPos() { Fw() ? g_api.PopTextWrapPos() : ImGui::PopTextWrapPos(); }
    bool BeginTooltip() { return Fw() ? g_api.BeginTooltip() : ImGui::BeginTooltip(); }
    void EndTooltip() { Fw() ? g_api.EndTooltip() : ImGui::EndTooltip(); }
    bool BeginTabBar(const char* a_id, ImGuiTabBarFlags a_flags) { return Fw() ? g_api.BeginTabBar(a_id, a_flags) : ImGui::BeginTabBar(a_id, a_flags); }
    void EndTabBar() { Fw() ? g_api.EndTabBar() : ImGui::EndTabBar(); }
    bool BeginTabItem(const char* a_label, bool* a_open, ImGuiTabItemFlags a_flags) { return Fw() ? g_api.BeginTabItem(a_label, a_open, a_flags) : ImGui::BeginTabItem(a_label, a_open, a_flags); }
    void EndTabItem() { Fw() ? g_api.EndTabItem() : ImGui::EndTabItem(); }
    bool BeginChild(const char* a_id, const ImVec2& a_size, ImGuiChildFlags a_childFlags, ImGuiWindowFlags a_flags)
    {
        return Fw() ? g_api.BeginChild(a_id, a_size, a_childFlags, a_flags) : ImGui::BeginChild(a_id, a_size, a_childFlags, a_flags);
    }
    void EndChild() { Fw() ? g_api.EndChild() : ImGui::EndChild(); }
    bool BeginTable(const char* a_id, int a_cols, ImGuiTableFlags a_flags, const ImVec2& a_outer, float a_inner)
    {
        return Fw() ? g_api.BeginTable(a_id, a_cols, a_flags, a_outer, a_inner) : ImGui::BeginTable(a_id, a_cols, a_flags, a_outer, a_inner);
    }
    void EndTable() { Fw() ? g_api.EndTable() : ImGui::EndTable(); }
    void TableNextRow(ImGuiTableRowFlags a_flags, float a_minH) { Fw() ? g_api.TableNextRow(a_flags, a_minH) : ImGui::TableNextRow(a_flags, a_minH); }
    bool TableNextColumn() { return Fw() ? g_api.TableNextColumn() : ImGui::TableNextColumn(); }
    void TableSetupColumn(const char* a_label, ImGuiTableColumnFlags a_flags, float a_w, ImGuiID a_id)
    {
        Fw() ? g_api.TableSetupColumn(a_label, a_flags, a_w, a_id) : ImGui::TableSetupColumn(a_label, a_flags, a_w, a_id);
    }
    void TableSetupScrollFreeze(int a_cols, int a_rows) { Fw() ? g_api.TableSetupScrollFreeze(a_cols, a_rows) : ImGui::TableSetupScrollFreeze(a_cols, a_rows); }
    void TableHeadersRow() { Fw() ? g_api.TableHeadersRow() : ImGui::TableHeadersRow(); }
    void OpenPopup(const char* a_id, ImGuiPopupFlags a_flags)
    {
        if (Fw()) {
            g_api.OpenPopup(a_id, a_flags);
        } else {
            (void)ImGui::OpenPopup(a_id, a_flags);
        }
    }
    bool BeginPopup(const char* a_id, ImGuiWindowFlags a_flags) { return Fw() ? g_api.BeginPopup(a_id, a_flags) : ImGui::BeginPopup(a_id, a_flags); }
    bool BeginPopupModal(const char* a_name, bool* a_open, ImGuiWindowFlags a_flags) { return Fw() ? g_api.BeginPopupModal(a_name, a_open, a_flags) : ImGui::BeginPopupModal(a_name, a_open, a_flags); }
    void EndPopup() { Fw() ? g_api.EndPopup() : ImGui::EndPopup(); }
    void CloseCurrentPopup() { Fw() ? g_api.CloseCurrentPopup() : ImGui::CloseCurrentPopup(); }
    void SetNextWindowSize(const ImVec2& a_size, ImGuiCond a_cond) { Fw() ? g_api.SetNextWindowSize(a_size, a_cond) : ImGui::SetNextWindowSize(a_size, a_cond); }

    bool InputText(const char* a_label, char* a_buf, std::size_t a_size, ImGuiInputTextFlags a_flags)
    {
        return Fw() ? g_api.InputText(a_label, a_buf, a_size, MapInputFlags(a_flags), nullptr, nullptr) : ImGui::InputText(a_label, a_buf, a_size, a_flags);
    }
    bool CollapsingHeader(const char* a_label, ImGuiTreeNodeFlags a_flags) { return Fw() ? g_api.CollapsingHeader(a_label, a_flags) : ImGui::CollapsingHeader(a_label, a_flags); }
    void BulletText(const char* a_fmt, ...)
    {
        va_list args;
        va_start(args, a_fmt);
        const char* s = Format(a_fmt, args);
        va_end(args);
        Fw() ? g_api.BulletText("%s", s) : ImGui::BulletText("%s", s);
    }
    void Indent(float a_w) { Fw() ? g_api.Indent(a_w) : ImGui::Indent(a_w); }
    void Unindent(float a_w) { Fw() ? g_api.Unindent(a_w) : ImGui::Unindent(a_w); }
    void SetKeyboardFocusHere(int a_offset) { Fw() ? g_api.SetKeyboardFocusHere(a_offset) : ImGui::SetKeyboardFocusHere(a_offset); }
    void SetItemDefaultFocus() { Fw() ? g_api.SetItemDefaultFocus() : ImGui::SetItemDefaultFocus(); }
    void SetCursorPosX(float a_x) { Fw() ? g_api.SetCursorPosX(a_x) : ImGui::SetCursorPosX(a_x); }
    float GetScrollY() { return Fw() ? g_api.GetScrollY() : ImGui::GetScrollY(); }
    float GetScrollMaxY() { return Fw() ? g_api.GetScrollMaxY() : ImGui::GetScrollMaxY(); }
    void SetScrollHereY(float a_ratio) { Fw() ? g_api.SetScrollHereY(a_ratio) : ImGui::SetScrollHereY(a_ratio); }
    void SetClipboardText(const char* a_text) { Fw() ? g_api.SetClipboardText(a_text) : ImGui::SetClipboardText(a_text); }
    float GetFontSize() { return Fw() ? g_api.GetFontSize() : ImGui::GetFontSize(); }
    ImVec2 CalcTextSize(const char* a_text)
    {
        if (!Fw()) return ImGui::CalcTextSize(a_text, nullptr, true);
        ImVec2 v{};
        g_api.CalcTextSize(&v, a_text, nullptr, true, -1.0f);
        return v;
    }
    void SetWindowFontScale(float a_scale) { Fw() ? g_api.SetWindowFontScale(a_scale) : ImGui::SetWindowFontScale(a_scale); }
    ImVec2 GetCursorScreenPos()
    {
        if (!Fw()) return ImGui::GetCursorScreenPos();
        ImVec2 v{};
        g_api.GetCursorScreenPos(&v);
        return v;
    }

    void DrawDot(const ImVec2& a_center, float a_radius, const ImVec4& a_col)
    {
        const auto color = ImGui::ColorConvertFloat4ToU32(a_col);
        if (Fw()) {
            g_api.AddCircleFilled(g_api.GetWindowDrawList(), a_center, a_radius, color, 0);
        } else {
            ImGui::GetWindowDrawList()->AddCircleFilled(a_center, a_radius, color);
        }
    }

    void DrawLabel(const ImVec2& a_at, const ImVec2& a_end, const ImVec4& a_col, const char* a_text)
    {
        const auto  color = ImGui::ColorConvertFloat4ToU32(a_col);
        const char* stop = std::strchr(a_text, '\n');
        if (Fw()) {
            auto* list = g_api.GetWindowDrawList();
            g_api.PushClipRect(list, a_at, a_end, true);
            g_api.AddText(list, a_at, color, a_text, stop);
            g_api.PopClipRect(list);
        } else {
            auto* list = ImGui::GetWindowDrawList();
            list->PushClipRect(a_at, a_end, true);
            list->AddText(a_at, color, a_text, stop);
            list->PopClipRect();
        }
    }

    void DragSource(const char* a_kind, const std::string& a_what, const char* a_label)
    {
        if (!(Fw() ? g_api.BeginDragDropSource(0) : ImGui::BeginDragDropSource())) return;
        if (Fw()) {
            g_api.SetDragDropPayload(a_kind, a_what.data(), a_what.size(), 0);
        } else {
            ImGui::SetDragDropPayload(a_kind, a_what.data(), a_what.size());
        }
        TextUnformatted(a_label);
        Fw() ? g_api.EndDragDropSource() : ImGui::EndDragDropSource();
    }

    std::string DropTarget(const char* a_kind)
    {
        if (!(Fw() ? g_api.BeginDragDropTarget() : ImGui::BeginDragDropTarget())) return {};
        std::string out;
        // Data and DataSize open the struct in every version of Dear ImGui
        if (const auto* load = Fw() ? g_api.AcceptDragDropPayload(a_kind, 0) : ImGui::AcceptDragDropPayload(a_kind)) {
            out.assign(static_cast<const char*>(load->Data), static_cast<std::size_t>(load->DataSize));
        }
        Fw() ? g_api.EndDragDropTarget() : ImGui::EndDragDropTarget();
        return out;
    }

    void ProgressBar(float a_frac, const ImVec2& a_size, const char* a_overlay)
    {
        Fw() ? g_api.ProgressBar(a_frac, a_size, a_overlay) : ImGui::ProgressBar(a_frac, a_size, a_overlay);
    }
}
