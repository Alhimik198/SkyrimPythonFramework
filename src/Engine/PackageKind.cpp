// SPDX-License-Identifier: GPL-3.0-or-later
//
// The table of procedures and the rule that tells everyday life from business are adapted from
//   APMF / Harbinger  https://github.com/marthofdoom/APMF  (MIT, Copyright (c) 2026 marth)
// Full notice: THIRD_PARTY_NOTICES.md.

#include "Engine/PackageKind.h"

#include "Engine/EngineClass.h"

namespace SPF::Engine
{
	const char* VtableClassName(std::uintptr_t a_vtable)
	{
		const auto& mod = REL::Module::get();
		const auto  base = mod.base();
		const auto  rdata = mod.segment(REL::Segment::rdata);
		const auto  data = mod.segment(REL::Segment::data);
		const auto  inSeg = [](const auto& a_seg, std::uintptr_t a_addr, std::size_t a_size) {
			return a_addr >= a_seg.address() && a_addr + a_size <= a_seg.address() + a_seg.size();
		};
		if (a_vtable < sizeof(void*) || !inSeg(rdata, a_vtable - sizeof(void*), sizeof(void*))) return nullptr;
		const auto colAddr = *reinterpret_cast<const std::uintptr_t*>(a_vtable - sizeof(void*));
		if (!inSeg(rdata, colAddr, 0x18)) return nullptr;
		const auto* col = reinterpret_cast<const std::uint32_t*>(colAddr);
		if (col[0] != 1 || col[5] != static_cast<std::uint32_t>(colAddr - base)) return nullptr;
		const auto name = base + col[3] + 0x10;
		if (!inSeg(data, name, 256)) return nullptr;
		const auto* text = reinterpret_cast<const char*>(name);
		return text[0] == '.' && std::memchr(text, 0, 256) ? text : nullptr;
	}

	const char* ClassNameOf(const void* a_object)
	{
		return a_object ? VtableClassName(*static_cast<const std::uintptr_t*>(a_object)) : nullptr;
	}

	namespace
	{
		enum class Role : std::uint8_t
		{
			kEveryday,
			kOnTheWay,  // getting there and opening the way: says nothing by itself
			kBusiness
		};

		struct Procedure
		{
			std::string_view name;  // of the class, without ".?AVBGSProcedure" and "@@"
			const char*      activity;
			Role             role;
		};
		constexpr Procedure kProcedures[] = {
			{ "Follow", "follow", Role::kEveryday },
			{ "FollowTo", "follow", Role::kEveryday },
			{ "Wait", "wait", Role::kEveryday },
			{ "HoldPosition", "wait", Role::kEveryday },
			{ "Sandbox", "sandbox", Role::kEveryday },
			{ "Sit", "sit", Role::kEveryday },
			{ "Sleep", "sleep", Role::kEveryday },
			{ "Eat", "eat", Role::kEveryday },
			{ "UseIdleMarker", "idle_marker", Role::kEveryday },
			{ "Wander", "wander", Role::kEveryday },
			{ "KeepAnEyeOn", "watch", Role::kEveryday },
			{ "Done", "done", Role::kEveryday },
			{ "Guard", "guard", Role::kEveryday },
			{ "Patrol", "patrol", Role::kEveryday },
			{ "Travel", "travel", Role::kOnTheWay },
			{ "Lock", "lock_doors", Role::kOnTheWay },
			{ "Unlock", "unlock_doors", Role::kOnTheWay },
			{ "Find", "find", Role::kOnTheWay },
			{ "Acquire", "acquire", Role::kOnTheWay },
			{ "Escort", "escort", Role::kBusiness },
			{ "Dialogue", "dialogue", Role::kBusiness },
			{ "DialogueActivate", "dialogue", Role::kBusiness },
			{ "ForceGreet", "force_greet", Role::kBusiness },
			{ "Say", "say", Role::kBusiness },
			{ "Shout", "shout", Role::kBusiness },
			{ "Activate", "activate", Role::kBusiness },
			{ "UseMagic", "use_magic", Role::kBusiness },
			{ "UseWeapon", "use_weapon", Role::kBusiness },
			{ "Flee", "flee", Role::kBusiness },
			{ "Pursue", "pursue", Role::kBusiness },
			{ "Hover", "hover", Role::kBusiness },
			{ "Orbit", "orbit", Role::kBusiness },
			{ "FlightGrab", "flight_grab", Role::kBusiness },
		};

		// Packages without procedures: old ones, and those the engine makes itself for a moment.
		PackageKind KindOfType(RE::PACKAGE_TYPE a_type)
		{
			using T = RE::PACKAGE_TYPE;
			switch (a_type) {
			case T::kFollow:
			case T::kAccompany: return { "follow", false };
			case T::kEat: return { "eat", false };
			case T::kSleep: return { "sleep", false };
			case T::kWander: return { "wander", false };
			case T::kSandbox: return { "sandbox", false };
			case T::kPatrol: return { "patrol", false };
			case T::kGuard: return { "guard", false };
			case T::kDoNothing: return { "wait", false };
			case T::kGetUpFromChairBed: return { "get_up", false };
			case T::kMovementBlocked: return { "movement_blocked", false };
			case T::kSpectator: return { "spectator", true };
			case T::kTravel: return { "travel", true };
			case T::kEscort: return { "escort", true };
			case T::kDialogue:
			case T::kInGameDialogue: return { "dialogue", true };
			case T::kFlee:
			case T::kFleeNotCombat: return { "flee", true };
			case T::kAlarm: return { "alarm", true };
			case T::kSearchForAttacker: return { "search", true };
			default: return { "other", true };
			}
		}

		struct Walk
		{
			int              budget{ 256 };
			bool             unknown{ false };
			const Procedure* everyday{ nullptr };
			const Procedure* onTheWay{ nullptr };
			const Procedure* business{ nullptr };
		};

		void Look(const RE::IProcedureTreeItem* a_node, int a_depth, Walk& a_walk)
		{
			constexpr std::string_view kPrefix = ".?AVBGSProcedure";
			if (!a_node || a_walk.unknown || a_walk.business) return;
			const auto* raw = a_depth <= 8 && --a_walk.budget >= 0 ? ClassNameOf(a_node) : nullptr;
			const auto  node = raw ? std::string_view(raw) : std::string_view{};
			if (node == ".?AVBGSProcedureTreeProcedure@@") {
				const auto* procRaw = ClassNameOf(static_cast<const RE::BGSProcedureTreeProcedure*>(a_node)->procedure);
				auto        name = procRaw ? std::string_view(procRaw) : std::string_view{};
				if (name.starts_with(kPrefix) && name.ends_with("@@")) {
					name = name.substr(kPrefix.size(), name.size() - kPrefix.size() - 2);
					for (const auto& known : kProcedures) {
						if (known.name != name) continue;
						auto& first = known.role == Role::kBusiness ? a_walk.business :
						              known.role == Role::kEveryday ? a_walk.everyday :
						                                              a_walk.onTheWay;
						if (!first) first = &known;
						return;
					}
				}
			} else if (node == ".?AVBGSProcedureTreeSequence@@" || node == ".?AVBGSProcedureTreeStacked@@" ||
					   node == ".?AVBGSProcedureTreeSimultaneous@@" || node == ".?AVBGSProcedureTreeRandom@@") {
				for (const auto* kid : static_cast<const RE::BGSProcedureTreeBranch*>(a_node)->conditions) Look(kid, a_depth + 1, a_walk);
				return;
			}
			a_walk.unknown = true;
		}
	}

	PackageKind KindOfPackage(const RE::TESPackage* a_package)
	{
		using T = RE::PACKAGE_TYPE;
		if (!a_package) return { "none", false };
		const auto custom = [](const RE::TESPackage* a_p) {
			const auto type = a_p->packData.packType.get();
			return type == T::kPackage || type == T::kPackageTemplate;
		};
		if (!custom(a_package)) return KindOfType(a_package->packData.packType.get());
		// A package that uses a template may keep no tree of its own.
		const RE::IProcedureTreeItem* tree = nullptr;
		for (int hop = 0; hop < 4 && a_package && !tree && custom(a_package); ++hop) {
			const auto* data = static_cast<const RE::TESCustomPackageData*>(a_package->data);
			if (!data) break;
			tree = data->procedureTree;
			a_package = data->templateParent;
		}
		Walk walk;
		Look(tree, 0, walk);
		if (walk.business) return { walk.business->activity, true };
		if (walk.unknown) return {};
		if (walk.everyday) return { walk.everyday->activity, false };
		if (walk.onTheWay) return { walk.onTheWay->activity, true };  // nothing but the way: it is going somewhere
		return {};
	}
}
