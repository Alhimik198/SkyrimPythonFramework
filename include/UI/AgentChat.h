#pragma once

#include "UI/ControlCenter.h"

/// The small window where the player writes to the AI without leaving the game. What was written waits
/// here until Python takes it (`_agent_chat.py`); nothing but this window can put a line in.
namespace SPF::UI::AgentChat
{
	/// The same state that the AI Assistant tab gets.
	void SetState(const nlohmann::json& a_state);

	/// The assistant and the window are on, and a program is allowed. Else its key belongs to others.
	bool  Available() noexcept;
	bool  IsOpen() noexcept;
	void  SetOpen(bool a_open);
	float OpenFor() noexcept;  // seconds

	HotkeyChoice Key();
	void         SetKey(const HotkeyChoice& a_key);
	HotkeyChoice DefaultKey() noexcept;

	/// A key kept in the settings of the menu.
	HotkeyChoice KeptKey(const char* a_name, const HotkeyChoice& a_default);

	bool Allowed() noexcept;  // the assistant is on and a program has access

	/// Puts a line of the player in. Only for the window and for the microphone.
	bool Say(std::string_view a_text, bool a_aloud);

	struct Line
	{
		std::string text;
		bool        aloud{ false };
	};
	std::vector<Line>        TakeLines();
	void                     Draw();
}
