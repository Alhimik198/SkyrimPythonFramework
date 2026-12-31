#pragma once

#include <cstdint>
#include <optional>

/// Stretches out the arm of an actor to a point in the world, on top of whatever it is doing:
/// the game has no such animation for seated people, and none that knows where the thing stands.
namespace SPF::Engine::ArmReach
{
	struct State
	{
		float         weight{ 0.0f };     // 0..1, how far out the arm is
		float         distance{ -1.0f };  // of the hand to the point, at its best
		std::uint32_t frames{ 0 };        // the pose was changed so often
	};

	/// `a_hand`: 0 the nearer one, 1 right, 2 left. `a_where`: when in the frame the bones are turned,
	/// bits 1 after the animation, 2 after the update of the actor, 4 before the skeleton is placed.
	bool Start(RE::FormID a_actorId, float a_x, float a_y, float a_z, std::uint32_t a_hand, std::uint32_t a_where);
	/// Game thread, in every frame anew: the hand stays at a point that moves. The arm goes back by
	/// itself when the calls end.
	void Hold(RE::FormID a_actorId, RE::NiAVObject* a_root, const RE::NiPoint3& a_to, std::uint32_t a_hand);
	void Stop(RE::FormID a_actorId);
	void Clear();
	std::optional<State> Get(RE::FormID a_actorId);
}
