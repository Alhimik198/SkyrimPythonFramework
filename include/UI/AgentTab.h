#pragma once

#include <string>

namespace SPF::UI::AgentTab
{
	/// What Python knows about connected AI programs (`_agent_link.py`), as JSON.
	void Publish(const std::string& a_json);
	/// The "AI Assistant" page: who may play, what happens now, how to connect a program.
	void Draw();
}
