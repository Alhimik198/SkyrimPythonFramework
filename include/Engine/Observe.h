#pragma once

#include "Engine/GameApi.h"

#include <nlohmann/json.hpp>

struct ID3D11Device;
struct ID3D11DeviceContext;

namespace SPF::Engine::Observe
{
	// What a script (or a developer over Live Link) needs to see the game from outside.

	struct Clip
	{
		std::string node;       // name of the clip in the behavior graph
		std::string animation;  // the .hkx file
		float       time{ 0.0f };
		float       duration{ 0.0f };
		float       speed{ 1.0f };
		bool        looping{ false };
		bool        finished{ false };
	};

	struct Sound
	{
		std::string  name;      // sound descriptor
		std::string  category;
		RE::FormID   descriptorId{ 0 };
		RE::NiPoint3 pos;
		float        distance{ 0.0f };
		float        volume{ 1.0f };
		float        duration{ 0.0f };
		float        age{ 0.0f };
		bool         playing{ false };
		std::uint32_t file{ 0 }, dir{ 0 };  // what the engine keeps of the file: hashes of its name and folder
	};

	struct Path
	{
		bool                      reachable{ false };
		std::string               note;
		std::vector<RE::NiPoint3> points;
	};

	/// Data loaded: hooks the engine's sounds. They are recorded only while somebody asks for them.
	void Install();

	std::optional<std::vector<Clip>> GetActiveClips(RE::FormID a_actorId);
	std::optional<std::map<std::string, RE::NiPoint3>> GetNodePositions(RE::FormID a_refId, std::vector<std::string> a_names);
	std::optional<std::vector<Sound>> GetRecentSounds(float a_seconds, float a_radius);
	std::optional<Path>               FindPath(RE::NiPoint3 a_from, RE::NiPoint3 a_to);
	/// Walkable triangles around a point, nine numbers each.
	std::optional<std::vector<float>> GetNavmesh(RE::NiPoint3 a_center, float a_radius);
	/// See Inspect::GetNavmeshFacts.
	std::optional<nlohmann::json> GetNavmeshFacts(RE::NiPoint3 a_center, float a_radius);

	/// Asks for a picture of the next frame. The event `screenshot_saved` tells how it went.
	/// Labels are numbers in small boxes, for pictures that an AI looks at.
	struct Label
	{
		float         x{ 0.0f }, y{ 0.0f };  // 0..1 from the top left corner
		std::string   digits;
		std::uint32_t color{ 0xFFFFFF };     // 0xRRGGBB
	};
	/// a_window: the window as the desktop shows it, with what other plugins draw over the frame.
	bool RequestScreenshot(std::string a_name, std::uint32_t a_maxWidth, std::vector<Label> a_labels = {}, bool a_window = false);
	/// Render thread, just before the frame is shown.
	void OnFrameReady() noexcept;
}
