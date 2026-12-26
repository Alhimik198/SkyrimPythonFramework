#pragma once

#include <optional>
#include <string>
#include <vector>

namespace SPF::Engine::PlayerView
{
	// Where the player looks and what lies on the way of the look.

	/// Turns the player and the camera behind; radians, pitch down is positive. With a_glide the
	/// view gets there smoothly, frame by frame, in about three times that many seconds.
	bool Look(float a_yaw, float a_pitch, float a_glide);

	/// Keeps the view on a reference (its head, else the middle of its model) for a_seconds, 0 = until
	/// told otherwise, ten minutes at most. Look() takes the view for a moment, then it comes back.
	/// a_ref 0 lets go.
	bool       Hold(RE::FormID a_ref, float a_glide, float a_seconds);
	RE::FormID Held();
	void       LetGoAll();  // on the main thread
	void       OnFrame();  // on the main thread, once a frame

	bool SetFirstPerson(bool a_first);

	struct Hit
	{
		bool         hit{ false };
		RE::NiPoint3 pos;       // the end of the ray when nothing was hit
		RE::NiPoint3 normal;
		float        distance{ 0.0f };
		RE::FormID   refId{ 0 };  // 0: terrain, or a thing that is no reference
		int          layer{ -1 };
	};
	struct Ray
	{
		RE::NiPoint3 from, to;
	};
	/// The first thing each ray meets, on a collision layer (RE::COL_LAYER). The player is passed through.
	std::optional<std::vector<Hit>> CastRays(std::vector<Ray> a_rays, int a_layer);

	struct Mark
	{
		RE::FormID   refId{ 0 };
		RE::NiPoint3 pos;          // of the head or the middle of the model
		float        x{ 0.0f };    // on the picture, 0..1 from the left
		float        y{ 0.0f };    // and from the top
		float        distance{ 0.0f };  // from the camera
		bool         onScreen{ false };
		bool         visible{ false };  // on the picture and nothing before it
		RE::FormID   behind{ 0 };       // what hides it, if that is a reference
	};
	/// Where references are on the player's screen. Those that are not loaded are left out.
	std::optional<std::vector<Mark>> GetMarks(std::vector<RE::FormID> a_refs);
}
