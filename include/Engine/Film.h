#pragma once

#include <string>

struct ID3D11Device;
struct ID3D11DeviceContext;
struct IDXGISwapChain;

/// The last seconds of the game in small frames, and several of them on one picture.
/// The video card makes the frames small, so the game hardly notices. Nothing is recorded, and no
/// memory is held, while nobody asked for it.
namespace SPF::Engine::Film
{
	/// Go on recording for so many seconds from now; 0 stops.
	void Keep(double a_seconds);

	struct Shot
	{
		std::string   name;
		double        seconds{ 5.0 };
		std::uint32_t frames{ 6 };
		std::uint32_t maxWidth{ 1440 };
		bool          ahead{ false };  // the seconds that come, not those that were
		float         zoom{ 1.0f };    // only with `ahead`: the middle of the screen, larger
	};
	/// The event `screenshot_saved` tells how it went.
	bool Request(Shot a_shot);

	/// Render thread, just before the frame is shown. False while there is nothing to do.
	bool Wanted() noexcept;
	void OnFrameReady(ID3D11Device* a_device, ID3D11DeviceContext* a_context, IDXGISwapChain* a_chain);
	void Drop() noexcept;  // render thread, after an error
}
