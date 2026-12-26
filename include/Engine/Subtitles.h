#pragma once

#include <string>

namespace SPF::Engine::Subtitles
{
	/// Puts a line where the game shows speech, under the name of the speaker. It goes into the
	/// game's own list, so mods that draw subtitles their way show it too.
	bool Show(RE::FormID a_speaker, std::string a_text, float a_seconds);

	/// Takes away lines whose time is over. Nobody else would: they have no voice that ends.
	void OnFrame();
	void Forget();
}
