#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace SPF::Engine::Question
{
	/// Asks the player in the game's own message box. The answer comes as the event
	/// "question_answered" with `question_id` and `button`, counted from 0.
	/// `a_cancel` is the button that Esc presses; below 0 there is no way out but an answer.
	bool Show(std::uint32_t a_id, std::string a_text, std::vector<std::string> a_buttons, std::int32_t a_cancel);

	/// Esc was pressed. True when a question of ours is open and has a way out: it is taken.
	/// The windows of the game and their skins do not all know Esc here.
	bool Cancel();

	/// The window went away with its world, unanswered.
	void Forget();
}
