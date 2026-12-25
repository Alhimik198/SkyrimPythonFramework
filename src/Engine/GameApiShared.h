#pragma once

// Helpers of the GameApi*.cpp files, for the game thread only.
#include "Engine/GameApi.h"

namespace SPF::Engine::Shared
{
	std::optional<ActorSnapshot> BuildActorSnapshot(RE::Actor* a_actor);
	NearbyRefSnapshot            BuildNearbyRefSnapshot(RE::TESObjectREFR* a_ref, float a_distance);
	void AppendKeywordForm(const RE::BGSKeywordForm* a_kwForm, std::vector<std::string>& a_out, std::size_t a_limit);
}
