#pragma once

#include "PCH.h"

namespace SPF::Engine::PackageFactory
{
	// AI packages built in memory, so an NPC can get a destination or target of its own without an
	// .esp record. Each is assembled the way the engine loads a package that uses a template: the
	// procedure tree and input names are shared with the vanilla template, the inputs are private.
	//
	// Every function runs on the game thread. Packages are never freed, only reused.

	struct Place
	{
		RE::TESObjectCELL*  cell{ nullptr };  // the whole cell, or
		RE::ObjectRefHandle ref{};            // within radius of a reference
		std::uint32_t       radius{ 0 };
	};

	// nullptr when the vanilla record does not look as expected (the reason is logged).
	RE::TESPackage* MakeTravel(RE::FormID a_actorId, const Place& a_place, std::uint8_t a_speed);
	RE::TESPackage* MakeSandbox(RE::FormID a_actorId, const Place& a_place);
	RE::TESPackage* MakeFollow(RE::FormID a_actorId, RE::ObjectRefHandle a_target, float a_min, float a_max);

	RE::TESPackage* MakeUse(RE::FormID a_actorId, RE::ObjectRefHandle a_furniture);

	// Casts the spell at the target again and again; a_seconds is how long a held spell lasts.
	// No target = itself.
	RE::TESPackage* MakeMagic(RE::FormID a_actorId, RE::MagicItem* a_spell, RE::ObjectRefHandle a_target, float a_seconds);

	RE::TESPackage* MakeShout(RE::FormID a_actorId, RE::TESShout* a_shout, RE::ObjectRefHandle a_target);

	// Attacks the target with a weapon the actor has, without starting a fight; a_pause seconds between barrages.
	RE::TESPackage* MakeWeapon(RE::FormID a_actorId, RE::ObjectRefHandle a_target, bool a_ranged, bool a_damage, float a_pause);

	// The package is no longer offered to its actor; reused once the engine let go of it.
	void Retire(RE::TESPackage* a_package);

	// True for a package made here. Any thread.
	bool Owns(const RE::TESPackage* a_package);

	// A package made here does not exist after a restart, so a save must not name it. While the
	// game writes one, its actors point at the vanilla package it was made from.
	void BeforeSave();
	void AfterSave();
	bool HasSwaps();
	void ForgetSwaps();  // the running world is gone
}
