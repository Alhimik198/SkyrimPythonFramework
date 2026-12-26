#pragma once

#include "Engine/Picture.h"

struct HWND__;

namespace SPF::Engine::WindowShot
{
	/// What the window shows on the desktop, also what other plugins have drawn over the frame.
	/// Not in a thread of the game. Returns why it did not work, or nothing.
	std::string Grab(HWND__* a_window, Picture& a_out);
}
