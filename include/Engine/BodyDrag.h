#pragma once

#include <cstdint>
#include <optional>
#include <string>

/// People drag the dead behind them: one hand or foot of the body is pulled to a point beside the
/// walking actor in every frame, physics does the rest. Experimental, and on its own: without this
/// file, its line in SessionEnd and ControlCenter and its bindings the rest of SPF is as before.
namespace SPF::Engine::BodyDrag
{
	struct State
	{
		bool          active{ false };
		std::string   ended;            // why it is over: released, actor, body, far
		std::string   limb;             // the bone that is held
		float         gap{ 0.0f };      // of the limb to where the hand should be
		float         seconds{ 0.0f };
		std::uint32_t freed{ 0 };       // so often it was stuck and went through what held it
		bool          passing{ false };  // it does so now
	};

	/// `a_limb`: 0 the nearest, 1 a hand, 2 a foot. False: one of them is not loaded, the body is alive
	/// or has no such limb, or is too far away.
	/// `a_arm`: the actor holds the limb with the right hand, see ArmReach.
	bool Start(RE::FormID a_actorId, RE::FormID a_bodyId, std::uint32_t a_limb, bool a_arm);
	void Stop(RE::FormID a_actorId);
	void Clear();
	std::optional<State> Get(RE::FormID a_actorId);
	void OnFrame();  // game thread
}
