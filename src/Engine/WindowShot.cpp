#include "Engine/WindowShot.h"

namespace SPF::Engine::WindowShot
{
	std::string Grab(HWND__* a_window, Picture& a_out)
	{
		RECT rect{};
		if (!a_window || !::IsWindow(a_window) || !::GetClientRect(a_window, &rect)) return "no window";
		const int width = rect.right, height = rect.bottom;
		if (::IsIconic(a_window) || width < 16 || height < 16) return "the window of the game is minimized";

		const auto screen = ::GetDC(nullptr);
		const auto dc = ::CreateCompatibleDC(screen);
		BITMAPINFO info{};
		info.bmiHeader = { sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB };
		void*       bits = nullptr;
		const auto  bitmap = dc ? ::CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
		std::string error;
		if (!bitmap || !bits) {
			error = "no memory for the picture";
		} else {
			const auto     old = ::SelectObject(dc, bitmap);
			constexpr UINT kClientOnly = 1, kFullContent = 2;  // the second: also what the video card has drawn
			if (!::PrintWindow(a_window, dc, kClientOnly | kFullContent)) {
				error = "Windows gave no picture of the window";
			} else {
				::GdiFlush();
				a_out = ToBgr(static_cast<const std::uint8_t*>(bits), static_cast<std::size_t>(width) * 4, width, height, Pixels::kBgra);
				if (std::ranges::all_of(a_out.bgr, [](std::uint8_t a_value) { return a_value == 0; })) error = "the window is black for Windows (exclusive full screen?)";
			}
			::SelectObject(dc, old);
		}
		if (bitmap) ::DeleteObject(bitmap);
		if (dc) ::DeleteDC(dc);
		::ReleaseDC(nullptr, screen);
		return error;
	}
}
