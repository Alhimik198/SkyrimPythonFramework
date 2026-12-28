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

	struct Shape
	{
		std::array<float, 6>              box{};
		std::array<float, 2>              upper{};  // x and y of the middle of its upper third: where a backrest is
		std::vector<std::array<float, 5>> places;   // of furniture: x y z, where the person looks (radians), 1 sit 2 sleep 4 lean
	};

	/// What is seen of a model, from its vertices, without glow and helpers of the Creation Kit.
	/// The box in a plugin is often larger: for furniture it holds the people who use it. Loads the model.
	std::optional<Shape> Measure(RE::FormID a_id);
}
