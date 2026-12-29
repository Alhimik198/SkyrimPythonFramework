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

	std::vector<std::string> TakeLines();
	void                     Draw();
}
