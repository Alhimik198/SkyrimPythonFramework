#pragma once

#include <array>
#include <string>
#include <vector>

namespace SPF::Engine::Highlight
{
	// Marks for the eye: things in a colour and frames around places. Everything goes out by itself.

	using Color = std::array<float, 3>;

	/// Paints things for some seconds; the time starts anew when one is painted already. False when
	/// none of them is here.
	bool Paint(std::vector<RE::FormID> a_refs, Color a_color, float a_seconds);

	struct Frame
	{
		RE::NiPoint3 low, high;
		std::string  label;
		Color        color{ 1.0f, 0.1f, 0.1f };
	};
	void AddFrame(Frame a_frame, float a_seconds);

	void Clear();
	void Forget();   // the world goes away: touch nothing in it
	void OnFrame();  // on the main thread

	bool HasFrames();
	void DrawFrames();  // inside a frame of our ImGui
}
