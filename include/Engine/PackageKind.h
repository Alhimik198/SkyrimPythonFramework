#pragma once

#include "PCH.h"

namespace SPF::Engine
{
	// What an AI package does, told by the procedures it is made of.
	struct PackageKind
	{
		const char* activity{ "unknown" };  // "sandbox", "sit", "escort"...
		bool        busy{ true };           // more than everyday life: do not tear the NPC away
	};

	// On the game thread.
	PackageKind KindOfPackage(const RE::TESPackage* a_package);
}
