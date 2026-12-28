#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace SPF::Engine::Catalog
{
	/// A form that can stand in the world as a thing of its own.
	struct Entry
	{
		RE::FormID           id{ 0 };
		std::uint32_t        type{ 0 };
		std::string          name, editorId, plugin, model;
		bool                 scripted{ false };
		bool                 marker{ false };   // seen only in the Creation Kit
		bool                 carried{ false };  // a light that can be picked up, so it falls
		std::array<float, 6> box{};             // low x y z, high x y z around the origin, as the plugin says
	};

	/// All of them, without those made while playing. Takes some tens of milliseconds of the game: ask once.
	std::optional<std::vector<Entry>> ListPlaceable();

	/// The box of what is seen of a model, from its vertices, without glow and helpers of the Creation Kit.
	/// The box in a plugin is often larger: for furniture it holds the people who use it. Loads the model.
	std::optional<std::array<float, 6>> Measure(RE::FormID a_id);
}
