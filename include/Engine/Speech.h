#pragma once

#include <string>
#include <vector>

/// Speech made by the voices of Windows: no network, no files, nothing to install.
namespace SPF::Engine::Speech
{
	struct Voice
	{
		std::string id;
		std::string name;
		std::string language;  // "en-US"
		bool        usual{ false };  // the one chosen in Windows
	};

	enum class Stage : int
	{
		kSpeaking,
		kOver,
		kFailed
	};

	/// The first call looks for them, which takes a moment. Without a_wait it may return nothing yet.
	std::vector<Voice> Voices(bool a_wait);

	/// Says a line at once; one that is being said is cut short. An empty voice is that of Windows.
	/// a_volume 0..100, a_rate -10..10. Returns the number of the line, 0 when there is nothing to say.
	std::uint64_t Speak(std::string a_text, std::string a_voice, int a_volume, int a_rate);
	Stage         StageOf(std::uint64_t a_line);
	void          Silence();
}
