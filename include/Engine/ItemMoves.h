#pragma once

#include <cstdint>
#include <optional>

namespace SPF::Engine::ItemMoves
{
	/// Moves items from one bag, body or chest to another together with what makes them special:
	/// enchantments, tempering, names, owners. The special ones go first, worn ones are taken off
	/// and go last, quest items never go. Returns how many went, nullopt when the game did not answer.
	std::optional<std::int32_t> Move(RE::FormID a_from, RE::FormID a_to, RE::FormID a_item, std::int32_t a_count);

	/// Drops items on the ground as from the inventory menu. Returns the reference that lies there, or 0.
	std::optional<RE::FormID> Drop(RE::FormID a_actor, RE::FormID a_item, std::int32_t a_count);
}
