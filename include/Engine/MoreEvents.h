#pragma once

#include <string>
#include <vector>

namespace SPF::Engine::MoreEvents
{
	/// Events of the engine beyond those of EventBridge: seats, doors, weather, places, speech,
	/// crafting and the like. A sink costs next to nothing while nobody listens.
	void Install();
	void SetFilter(const std::vector<std::string>& a_eventNames);

	/// The weather has no event of its own: it is compared once a frame.
	void OnFrame();
	void ForgetWeather();
}
