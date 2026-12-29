#pragma once

#include <atomic>
#include <functional>
#include <vector>

/// The microphone that is chosen in Windows, only between Start and Stop.
namespace SPF::Engine::Microphone
{
	inline constexpr int kRate = 16000;

	/// a_done gets the sound on another thread; empty when there is no microphone.
	/// False: the last recording is still going on.
	bool  Start(float a_longest, std::function<void(std::vector<std::int16_t>)> a_done);
	void  Stop();
	bool  Hears() noexcept;  // the sound comes in: opening the microphone takes a moment
	float Level() noexcept;  // of now, 0..1
}
