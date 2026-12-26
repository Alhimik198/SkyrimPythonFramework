#pragma once

#include <imgui.h>

namespace SPF::UI::Style
{
	inline constexpr ImVec4 kPlain{ 0.88f, 0.88f, 0.88f, 1.0f };
	inline constexpr ImVec4 kSoft{ 0.68f, 0.68f, 0.68f, 1.0f };
	inline constexpr ImVec4 kDim{ 0.52f, 0.52f, 0.52f, 1.0f };
	inline constexpr ImVec4 kGood{ 0.40f, 0.85f, 0.48f, 1.0f };
	inline constexpr ImVec4 kWarn{ 1.00f, 0.75f, 0.30f, 1.0f };
	inline constexpr ImVec4 kBad{ 0.96f, 0.45f, 0.40f, 1.0f };

	/// Lengths in heights of the text, so that everything grows with it.
	float Em(float a_count);
	float TextWidth(const char* a_text);

	void Heading(const char* a_text);  // the name of what is shown
	void Caption(const char* a_text);  // above a part of it

	/// On with the same line when a_need fits there, else on the next one.
	void  Flow(float a_need);
	float BoxWidth(const char* a_label);  // of a checkbox or a button

	/// The left side of a line in a form; the control follows at a_right.
	void FormLabel(const char* a_text, float a_right);

	/// A line of a list: a dot, a name and a quieter line below. True when it was clicked.
	bool Row(const char* a_id, const char* a_title, const char* a_below, const ImVec4& a_dot, bool a_bright, bool a_selected);
}
