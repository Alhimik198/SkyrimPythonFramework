#pragma once

#include <algorithm>
#include <array>
#include <string_view>

namespace SPF::Engine
{
	/// What becomes of a script's wish while the game is being saved.
	enum class WhileSaving
	{
		kRun,
		kLater,  // right after the save
		kRefuse  // a question that gets no answer; nobody may wait for it in vain
	};

	/// a_standIn: not the game thread runs it, but the thread that writes the save, while the game
	/// thread stands. That one may read, and change plain values. All that touches the scene, the
	/// physics, menus or Papyrus could wait for ever for something the game thread holds.
	inline WhileSaving DecideWhileSaving(std::string_view a_tag, bool a_question, bool a_standIn)
	{
		// A save or a load inside of a save would tear both. A command may be either.
		if (a_tag == "SaveGame" || a_tag == "LoadGame" || a_tag == "RunConsole") return WhileSaving::kLater;
		if (!a_standIn) return WhileSaving::kRun;
		constexpr std::array<std::string_view, 4> values{ "SetGlobalValue", "SetGameSetting", "SetActivationBlocked", "SetTimeScale" };
		constexpr std::array<std::string_view, 4> reads{ "FormListHasForm", "ListVendors", "VendorTakes", "ReadBatch" };
		constexpr std::array<std::string_view, 4> begins{ "Get", "Has", "Is", "Lookup" };
		constexpr std::array<std::string_view, 8> deep{ "GetNavmesh", "GetNavmeshFacts", "GetSources", "GetLinks", "GetOrigin", "GetActiveClips", "GetNodePositions", "HasLineOfSight" };  // physics and models
		if (std::ranges::find(values, a_tag) != values.end()) return WhileSaving::kRun;
		if (!a_question) return WhileSaving::kLater;
		const bool read = std::ranges::find(reads, a_tag) != reads.end() || std::ranges::any_of(begins, [&](std::string_view a_word) { return a_tag.starts_with(a_word); });
		return read && std::ranges::find(deep, a_tag) == deep.end() ? WhileSaving::kRun : WhileSaving::kRefuse;
	}
}
