#pragma once

#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace SPF::Engine::WorldFacts
{
	/// Family and friends as the plugins have them: "wife", "brother"; ids of base forms.
	struct Relation
	{
		RE::FormID  npcId{ 0 };
		std::string kind;  // what that person is to the one asked about, in the language of the game
		bool        family{ false };
		int         rank{ 0 };  // 4 lover .. -4 archnemesis
	};
	std::optional<std::vector<Relation>> GetRelations(RE::FormID a_actor);

	struct Vendor
	{
		RE::FormID    factionId{ 0 }, chestId{ 0 };
		std::uint16_t opens{ 0 }, closes{ 0 };
		bool          buysStolen{ false };
		RE::FormID    chestCellId{ 0 };  // the place the goods are kept, the shop itself as a rule
	};
	std::optional<Vendor> GetVendor(RE::FormID a_actor);
	/// Every merchant faction of the game that keeps its goods in a chest.
	std::optional<std::vector<Vendor>> ListVendors();
	/// Whether the merchants of this faction trade in such things.
	std::optional<bool> VendorTakes(RE::FormID a_faction, RE::FormID a_item);

	std::optional<std::vector<RE::FormID>> GetCombatGroup(RE::FormID a_actor);
	std::optional<float>                   GetGroundHeight(float a_x, float a_y, float a_z);

	using Setting = std::variant<std::monostate, bool, double, std::string>;
	Setting GetSetting(std::string a_name, bool a_ini);
	bool    SetGameSetting(std::string a_name, double a_value);  // until the game is closed

	bool SaveGame(std::string a_name);
	bool LoadGame(std::string a_name);
	bool RunConsole(std::string a_command, RE::FormID a_target);
}
