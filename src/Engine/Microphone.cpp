#include "Engine/Microphone.h"

#include <mmsystem.h>

namespace SPF::Engine::Microphone
{
	namespace
	{
		std::atomic<bool>  g_on{ false };
		std::atomic<bool>  g_stop{ false };
		std::atomic<bool>  g_hears{ false };
		std::atomic<float> g_level{ 0.0f };

		constexpr std::size_t kPart = kRate / 20;  // 50 ms

		std::vector<std::int16_t> Record(float a_longest)
		{
			std::vector<std::int16_t> out;
			const HANDLE              filled = ::CreateEventW(nullptr, FALSE, FALSE, nullptr);
			WAVEFORMATEX              format{ WAVE_FORMAT_PCM, 1, kRate, kRate * 2, 2, 16, 0 };
			HWAVEIN                   device = nullptr;
			if (const auto error = ::waveInOpen(&device, WAVE_MAPPER, &format, reinterpret_cast<DWORD_PTR>(filled), 0, CALLBACK_EVENT); error != MMSYSERR_NOERROR) {
				logger::warn("[Microphone] cannot be opened (error {})", error);
				::CloseHandle(filled);
				return out;
			}
			std::array<std::array<std::int16_t, kPart>, 8> sound{};
			std::array<WAVEHDR, 8>                         parts{};
			for (std::size_t i = 0; i < parts.size(); ++i) {
				parts[i].lpData = reinterpret_cast<LPSTR>(sound[i].data());
				parts[i].dwBufferLength = static_cast<DWORD>(sizeof(sound[i]));
				::waveInPrepareHeader(device, &parts[i], sizeof(WAVEHDR));
				::waveInAddBuffer(device, &parts[i], sizeof(WAVEHDR));
			}
			::waveInStart(device);
			const auto most = static_cast<std::size_t>(a_longest * kRate);
			const auto dead = ::GetTickCount64() + static_cast<std::uint64_t>(a_longest * 1000.0f) + 2000;
			int        after = 5;  // the end of the last word comes after the key is let go
			for (std::size_t next = 0; out.size() < most && ::GetTickCount64() < dead;) {
				if (::WaitForSingleObject(filled, 500) == WAIT_TIMEOUT && g_stop) break;  // it was unplugged
				while (parts[next].dwFlags & WHDR_DONE) {
					const auto* from = sound[next].data();
					const auto  count = parts[next].dwBytesRecorded / 2;
					g_hears = true;
					int         peak = 0;
					for (DWORD i = 0; i < count; ++i) peak = std::max(peak, std::abs(static_cast<int>(from[i])));
					g_level = static_cast<float>(peak) / 32768.0f;
					out.insert(out.end(), from, from + count);
					parts[next].dwFlags &= ~static_cast<DWORD>(WHDR_DONE);
					::waveInAddBuffer(device, &parts[next], sizeof(WAVEHDR));
					next = (next + 1) % parts.size();
					if (g_stop) --after;
				}
				if (after <= 0) break;
			}
			::waveInReset(device);
			for (auto& part : parts) ::waveInUnprepareHeader(device, &part, sizeof(WAVEHDR));
			::waveInClose(device);
			::CloseHandle(filled);
			return out;
		}
	}

	bool Start(float a_longest, std::function<void(std::vector<std::int16_t>)> a_done)
	{
		if (g_on.exchange(true)) return false;
		g_stop = false;
		std::thread([a_longest, done = std::move(a_done)] {
			auto sound = Record(a_longest);
			g_hears = false;
			g_level = 0.0f;
			g_on = false;
			done(std::move(sound));
		}).detach();
		return true;
	}

	void  Stop() { g_stop = true; }
	bool  Hears() noexcept { return g_hears; }
	float Level() noexcept { return g_level; }
}
