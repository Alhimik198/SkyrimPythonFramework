#pragma once

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

namespace SPF::Runtime
{
	/// Speech into text on this computer, by whisper.cpp. It is no part of the mod: the player has it
	/// downloaded by a button. Files of fixed versions only, each checked by its SHA-256.
	class Whisper
	{
	public:
		enum class Kind
		{
			kQuick,  // the processor, a small model: any computer
			kBest,   // an NVIDIA card, a large model
			kTotal
		};
		struct State
		{
			bool        busy{ false };
			bool        installed[static_cast<int>(Kind::kTotal)]{};
			std::string file;           // what is being downloaded
			float       part{ 0.0f };   // of all the work, 0..1
			std::string error;
		};

		static Whisper* GetSingleton();
		static bool     HasNvidia();
		static int      Megabytes(Kind a_kind);

		State GetState();
		Kind  Chosen();
		std::optional<Kind> Usable();  // the chosen one, or the other when only that is there
		void  Choose(Kind a_kind);
		bool  Ready() { return Usable().has_value(); }

		void Install(Kind a_kind);  // on its own thread
		void Cancel() { cancel_ = true; }
		void Remove(Kind a_kind);

		/// 16 kHz, mono. Takes a second or more: never on the game's thread. The language is found by
		/// itself. Nothing is kept: the sound is deleted when it is read.
		std::string Transcribe(const std::vector<std::int16_t>& a_sound, std::string& a_error);

	private:
		void Look();  // what is on the disk; under the lock

		std::mutex          mutex_;
		std::mutex          run_;
		State               state_;
		std::uint64_t       looked_{ 0 };
		std::optional<Kind> chosen_;
		std::atomic<bool>   cancel_{ false };
	};
}
