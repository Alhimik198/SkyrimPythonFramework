#pragma once

#include "Engine/GameApi.h"

namespace SPF::Engine
{
	// Reversible, per-actor NPC control. Every setter names an owner (the script module id), so
	// everything a module changed is put back when it is unloaded, disabled, deleted or crashes.
	// The original values are captured once and also written to the SKSE cosave: changes the game
	// itself stores in a save (actor values, movement flags) are undone after that save is loaded.
	//
	// Techniques ported from (see THIRD_PARTY_NOTICES.md):
	//   PKID  - base NPC package list edits, voice type swap (GPL-3.0-or-later, destorydream)
	//   Horde - editor-location home, passive actors (GPL-3.0-or-later, Heath Brown)
	//   APMF  - package offer seat, clean stand-still, target pin, combat re-entry deny, combat
	//           action deny, sneak inputs (MIT, marth)
	class NpcControl
	{
	public:
		static constexpr std::uint32_t kRecordType = 'SPFN';
		static constexpr std::uint32_t kVersion = 1;

		enum Facet : std::uint32_t
		{
			kPackage = 1u << 0,    // per-actor package override
			kPackages = 1u << 1,   // package list of the base NPC
			kMovement = 1u << 2,   // hold position / follow with offset
			kTarget = 1u << 3,     // pinned combat target
			kCombat = 1u << 4,     // combat re-entry block
			kActions = 1u << 5,    // denied combat actions
			kSneak = 1u << 6,
			kVoice = 1u << 7,      // voice type of the base NPC
			kHome = 1u << 8,       // editor location
			kValues = 1u << 9,     // actor value overrides
			kAll = (1u << 10) - 1
		};

		enum Action : std::uint32_t
		{
			kMelee = 1u << 0,
			kRanged = 1u << 1,
			kSpell = 1u << 2,
			kShout = 1u << 3,
			kBlock = 1u << 4,
			kPotion = 1u << 5,
			kFlight = 1u << 6,
			kAllActions = (1u << 7) - 1
		};

		enum class ListEdit : std::uint32_t
		{
			kReplace = 0,
			kInsert = 1,
			kRemove = 2
		};

		struct AiState
		{
			bool                       valid{ false };
			std::optional<FormSnapshot> package;
			std::int32_t               packageType{ -1 };
			std::int32_t               procedureIndex{ -1 };
			std::string                activity{ "none" };  // see PackageKind
			bool                       busy{ false };
			bool                       inCombat{ false };
			bool                       fleeing{ false };
			bool                       sneaking{ false };
			RE::FormID                 combatTarget{ 0 };
			std::vector<RE::FormID>    combatTargets;
			std::uint32_t              controls{ 0 };  // Facet mask held through SPF
			RE::FormID                 scene{ 0 };     // scene the actor takes part in; it outranks orders
		};

		static NpcControl* GetSingleton();

		// kDataLoaded. Each hook is verified on its own; a feature that cannot be verified on the
		// running game version stays off and its setter returns false.
		void          Install();
		std::uint32_t SupportedFacets() const noexcept { return supported_.load(std::memory_order_acquire); }

		std::optional<AiState>                   GetAiState(RE::FormID a_actorId);
		std::optional<std::vector<FormSnapshot>> GetPackages(RE::FormID a_actorId);

		bool OverridePackage(RE::FormID a_actorId, RE::FormID a_packageId, std::string a_owner);
		bool EditPackages(RE::FormID a_actorId, std::uint32_t a_mode, std::vector<RE::FormID> a_packages,
			std::int32_t a_index, std::string a_owner);
		bool HoldPosition(RE::FormID a_actorId, std::string a_owner);
		// Turns towards a reference, or a point when a_targetId is 0, then holds the position.
		// Ends with the event npc_turn_end.
		bool TurnTo(RE::FormID a_actorId, RE::FormID a_targetId, float a_x, float a_y, std::string a_owner);
		bool FollowWithOffset(RE::FormID a_actorId, RE::FormID a_targetId, float a_x, float a_y, float a_z,
			float a_catchUpRadius, float a_followRadius, std::string a_owner);
		bool PinCombatTarget(RE::FormID a_actorId, RE::FormID a_targetId, std::string a_owner);
		bool BlockCombat(RE::FormID a_actorId, float a_seconds, bool a_stopCurrent, std::string a_owner);
		bool DenyCombatActions(RE::FormID a_actorId, std::uint32_t a_mask, std::string a_owner);
		bool ForceSneak(RE::FormID a_actorId, std::string a_owner);
		bool SetVoiceType(RE::FormID a_actorId, RE::FormID a_voiceTypeId, std::string a_owner);
		bool SetHome(RE::FormID a_actorId, RE::FormID a_refId, std::string a_owner);
		bool OverrideActorValue(RE::FormID a_actorId, std::string a_avName, float a_value, std::string a_owner);

		// Orders: a package made for this one NPC (PackageFactory), held as the kPackage facet.
		struct Where
		{
			RE::FormID                  form{ 0 };  // reference or cell; 0 = the point
			std::optional<RE::NiPoint3> point;      // neither = where the NPC stands
		};
		struct TravelOptions
		{
			float        radius{ 96.0f };
			std::uint8_t speed{ 0 };
			bool         stay{ false };
			bool         stopOnCombat{ true };
			float        timeout{ 0.0f };  // seconds, 0 = none
		};
		// Ends with the event npc_travel_end.
		bool Travel(RE::FormID a_actorId, Where a_where, TravelOptions a_options, std::string a_owner);
		// Walks to a piece of furniture and uses it (sits, sleeps, works) until released.
		// Ends with npc_travel_end too: "arrived" = is using it.
		bool UseFurniture(RE::FormID a_actorId, RE::FormID a_furnitureId, TravelOptions a_options, std::string a_owner);
		bool Follow(RE::FormID a_actorId, RE::FormID a_targetId, float a_min, float a_max, std::string a_owner);
		// Game thread. Keeps the essential/protected flag of this one actor against the engine, which
		// rewrites it from the base NPC on every update; not saved. WithGuard is for doing damage.
		static void SetGuard(RE::Actor* a_actor, bool a_essential, bool a_value);
		static void WithGuard(RE::Actor* a_actor, const std::function<void()>& a_fn);
		static void OnPlayerKey(std::uint32_t a_scanCode);  // a movement key takes the player back from the AI
		bool UseMagic(RE::FormID a_actorId, RE::FormID a_spellId, RE::FormID a_targetId, float a_seconds, std::string a_owner);
		bool UseWeapon(RE::FormID a_actorId, RE::FormID a_targetId, bool a_ranged, bool a_damage, float a_pause, std::string a_owner);
		bool Wander(RE::FormID a_actorId, Where a_where, float a_radius, std::string a_owner);

		// Only what a_owner holds; with a_force, whoever holds it.
		bool Release(RE::FormID a_actorId, std::uint32_t a_facets, std::string a_owner, bool a_force);
		bool ReleaseOwner(std::string a_owner);

		void OnFrame();           // any thread: watches travel orders and turns, retries undo of unloaded actors
		void OnSaving();          // the game is about to write a save
		void OnPreLoad();         // the running world is about to be discarded
		void OnRevert();          // base records back to their originals, all state dropped
		void Save(SKSE::SerializationInterface* a_intfc);
		void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length);
		void ApplyPendingUndo();  // game thread, first live frame after a successful load
		void DiscardPending();

	private:
		NpcControl() = default;

		std::atomic<std::uint32_t> supported_{ 0 };
	};
}
