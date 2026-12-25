#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace SPF::Engine::StolenItems
{
	/// Things in a bag that belong to somebody else. The game itself remembers whose they are,
	/// however they were taken: from a table, a chest or a pocket.
	struct Item
	{
		RE::FormID   formId{ 0 };
		std::string  name;
		std::int32_t count{ 0 };
		bool         worn{ false };
		std::int32_t value{ 0 };  // of one
		RE::FormID   ownerId{ 0 };  // NPC (base form) or faction
	};

	std::optional<std::vector<Item>> Get(RE::FormID a_holder);

	/// Moves everything of this owner, worn or not, to somebody. Quest items stay. Returns what went.
	std::optional<std::vector<Item>> GiveBack(RE::FormID a_holder, RE::FormID a_owner, RE::FormID a_to);
}
