#include "UI/Style.h"

#include <imgui_internal.h>

#include "UI/SmfGui.h"

namespace SPF::UI::Style
{
	namespace G = SmfGui;

	float Em(float a_count) { return a_count * G::GetFontSize(); }

	float TextWidth(const char* a_text) { return G::CalcTextSize(a_text).x; }

	void Heading(const char* a_text)
	{
		if (G::InFramework()) {  // its older ImGui has no fonts of any size
			G::SetWindowFontScale(1.35f);
			G::TextUnformatted(a_text);
			G::SetWindowFontScale(1.0f);
			return;
		}
		ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.35f);
		ImGui::TextUnformatted(a_text);
		ImGui::PopFont();
	}

	void Caption(const char* a_text) { G::TextColored(kSoft, "%s", a_text); }

	void Flow(float a_need)
	{
		G::SameLine();
		if (!G::InFramework() && ImGui::GetContentRegionAvail().x < a_need) ImGui::NewLine();
	}

	float BoxWidth(const char* a_label) { return TextWidth(a_label) + Em(1.9f); }

	void FormLabel(const char* a_text, float a_right)
	{
		G::AlignTextToFramePadding();
		G::PushTextWrapPos(G::GetCursorPosX() + a_right - Em(0.8f));
		const float x = G::GetCursorPosX();
		G::TextWrapped("%s", a_text);
		G::PopTextWrapPos();
		G::SameLine(x + a_right);
	}

	bool Row(const char* a_id, const char* a_title, const char* a_below, const ImVec4& a_dot, bool a_bright, bool a_selected)
	{
		G::PushID(a_id);
		bool clicked = false;
		if (G::InFramework()) {
			const float line = G::GetFontSize(), pad = Em(0.25f);
			const float height = pad * 2.0f + line * (*a_below ? 2.05f : 1.0f);
			const auto  at = G::GetCursorScreenPos();
			const ImVec2 to(at.x + G::GetContentRegionAvail().x - Em(0.3f), at.y + height);
			const float left = at.x + Em(1.3f);
			clicked = G::Selectable("##row", a_selected, 0, ImVec2(0.0f, height));
			if (*a_below && G::IsItemHovered() && (std::strchr(a_below, '\n') || TextWidth(a_below) > to.x - left)) G::SetTooltip("%s", a_below);
			G::DrawDot(ImVec2(at.x + Em(0.6f), at.y + pad + line * 0.55f), line * 0.2f, a_dot);
			G::DrawLabel(ImVec2(left, at.y + pad), to, a_bright ? kPlain : kDim, a_title);
			if (*a_below) G::DrawLabel(ImVec2(left, at.y + pad + line), to, kDim, a_below);
		} else {
			const float line = ImGui::GetTextLineHeight(), lower = line * 0.86f, pad = Em(0.3f);
			const float height = pad * 2.0f + line + (*a_below ? lower : 0.0f);
			const auto  at = ImGui::GetCursorScreenPos();
			const float width = ImGui::GetContentRegionAvail().x;
			clicked = ImGui::Selectable("##row", a_selected, 0, ImVec2(0.0f, height));
			const bool cut = ImGui::IsItemHovered() && *a_below;
			auto*      draw = ImGui::GetWindowDrawList();
			const float left = at.x + Em(1.3f);
			draw->AddCircleFilled(ImVec2(at.x + Em(0.6f), at.y + pad + line * 0.55f), line * 0.2f, ImGui::GetColorU32(a_dot));
			draw->PushClipRect(at, ImVec2(at.x + width, at.y + height), true);
			draw->AddText(ImVec2(left, at.y + pad), ImGui::GetColorU32(a_bright ? kPlain : kDim), a_title);
			draw->PopClipRect();
			bool longer = false;
			if (*a_below) {
				const char* end = std::strchr(a_below, '\n');
				const auto  to = ImVec2(at.x + width - Em(0.3f), at.y + height);
				ImGui::PushFont(nullptr, std::round(ImGui::GetStyle().FontSizeBase * 0.86f));
				ImGui::PushStyleColor(ImGuiCol_Text, kDim);
				longer = end || ImGui::CalcTextSize(a_below).x > to.x - left;
				ImGui::RenderTextEllipsis(draw, ImVec2(left, at.y + pad + line), to, to.x, a_below, end, nullptr);
				ImGui::PopStyleColor();
				ImGui::PopFont();
			}
			if (cut && longer) {
				ImGui::PushTextWrapPos(0.0f);
				ImGui::SetTooltip("%s", a_below);
				ImGui::PopTextWrapPos();
			}
		}
		G::PopID();
		return clicked;
	}
}
