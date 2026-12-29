#pragma once

#include "UI/ControlCenter.h"

/// Talking to the AI: hold a key, speak, let go. What was understood goes the same way as what is
/// written in the window (`AgentChat`).
namespace SPF::UI::VoiceInput
{
	HotkeyChoice Key();
	void         SetKey(const HotkeyChoice& a_key);
	HotkeyChoice DefaultKey() noexcept;  // ]

	void SetEnabled(bool a_on);  // the switch on the tab
	bool Available();            // a program is allowed, the switch is on, Whisper is there

	/// The key went down. False: it belongs to others now.
	bool Begin();
	void OnFrame();  // sees that the key was let go
	bool Visible();
	void Draw();
}
