#pragma once

/// NPCs without voices and without subtitles for a while, so that something else is heard.
/// The settings are the player's own: they are put back by themselves when the time is over, while
/// the menu with the settings is open (it writes them to the disk), and with another save.
namespace SPF::Engine::QuietNpcs
{
	/// 0 seconds ends it. Ten minutes at most.
	bool Set(float a_seconds);
	void OnFrame();
	void EndNow();
}
