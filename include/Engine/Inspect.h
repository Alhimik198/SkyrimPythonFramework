#pragma once

#include <nlohmann/json.hpp>

namespace SPF::Engine::Inspect
{
	// What the Creation Kit knows about a thing and a place, for somebody who looks for a fault.
	// Answers are JSON for Python; text in them may be in the code page of the game, so never dump() it.

	/// Post post load: notes what Base Object Swapper changes while references are read. Without it: nothing.
	void Install();

	std::optional<nlohmann::json> GetOrigin(RE::FormID a_id);
	std::optional<nlohmann::json> GetLinks(RE::FormID a_ref);
	/// Lamps and things with a sound of their own around a point.
	std::optional<nlohmann::json> GetSources(RE::NiPoint3 a_center, float a_radius);
	/// What is special in the navmesh around a point: doors, cover, water, borders of meshes.
	std::optional<nlohmann::json> GetNavmeshFacts(RE::NiPoint3 a_center, float a_radius);
}
