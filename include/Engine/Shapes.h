#pragma once

#include "Engine/Overlap.h"

#include <optional>
#include <vector>

namespace SPF::Engine::Shapes
{
	// Which things of the world are in each other, by the shapes they collide with.

	struct Found
	{
		RE::FormID       one{ 0 };   // the thing that was asked about; with capsules 0
		int              part{ -1 };  // number of the capsule
		RE::FormID       two{ 0 };
		Overlap::Meeting meeting;
		double           share{ 0.0 };  // of the thinnest side of the smaller one
		bool             twins{ false };  // two of the same kind in the same place
	};
	struct Result
	{
		std::vector<Found> found;
		int                unread{ 0 };  // shapes of a kind that cannot be read, or with too many triangles
	};
	/// What a thing is in, or with a_ref 0 which things around a_center are in each other. Of two
	/// things that belong to the building only twins are told. People count only as a_ref.
	std::optional<Result> Find(RE::FormID a_ref, RE::NiPoint3 a_center, float a_radius, float a_minDepth);
	/// What reaches into the capsules of a body that is not there.
	std::optional<Result> FindInCapsules(std::vector<Overlap::Piece> a_capsules, std::vector<RE::FormID> a_ignore, float a_minDepth);
}
