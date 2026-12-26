// SPDX-License-Identifier: GPL-3.0-or-later
//
// Package input layout and the travel location write are adapted from APMF / Harbinger
// (https://github.com/marthofdoom/APMF, MIT, Copyright (c) 2026 marth), which keeps its packages
// in a plugin. Building them in memory is SPF's own. Full notices: THIRD_PARTY_NOTICES.md.

#include "Engine/PackageFactory.h"

namespace SPF::Engine::PackageFactory
{
	namespace
	{
		enum class Kind
		{
			kTravel,
			kSandbox,
			kFollow,
			kUse,
			kMagic,
			kShout,
			kWeapon
		};

		// Vanilla packages without conditions or a quest, and the input uids their templates declare.
		constexpr RE::FormID  kTravelSource = 0x00097859;   // DefaultMoveToCustom05 (template Travel)
		constexpr RE::FormID  kSandboxSource = 0x000BFB6B;  // DefaultSandboxCurrentLocation1024 (Sandbox)
		constexpr RE::FormID  kFollowSource = 0x0004B037;   // DefaultFollowPlayer (Follow)
		constexpr RE::FormID  kUseSource = 0x00107DAB;      // PleagiusStartSit (SitTarget: any furniture)
		constexpr RE::FormID  kMagicSource = 0x0008572A;    // MG08AncanoParalyzePackage (UseMagic, near itself)
		constexpr RE::FormID  kShoutSource = 0x0010C050;    // GreybeardTrainingUnrelentingForceShout (Shout)
		constexpr RE::FormID  kWeaponSource = 0x0006A8E0;   // DushnikhYallGhorbashWeaponsTrain7x12Package (UseWeapon)
		constexpr std::int8_t kUidPlace = 0;                // "Place to Travel" / "Location"
		constexpr std::int8_t kUidTarget = 0;               // "Target to Follow"
		constexpr std::int8_t kUidFurniture = 0x10;         // SitTarget's "Target"
		constexpr std::int8_t kUidSpell = 3;                // UseMagic's inputs
		constexpr std::int8_t kUidMagicTarget = 4;
		constexpr std::int8_t kUidCastMin = 6;
		constexpr std::int8_t kUidCastMax = 7;
		constexpr std::int8_t kUidDualCast = 0xC;
		constexpr std::int8_t kUidShout = 4;                // Shout's inputs
		constexpr std::int8_t kUidShoutTarget = 5;
		constexpr std::int8_t kUidWeaponType = 1;           // UseWeapon's inputs
		constexpr std::int8_t kUidWeaponPlace = 3;
		constexpr std::int8_t kUidWeaponTarget = 4;
		constexpr std::int8_t kUidNoDamage = 6;
		constexpr std::int8_t kUidMinPause = 0xC;
		constexpr std::int8_t kUidMaxPause = 0xD;
		constexpr std::int8_t kUidMin = 1;
		constexpr std::int8_t kUidMax = 2;

		// A pointer input is { vptr, IPackageData vptr, data, pointer }; lists hold its second base.
		static_assert(sizeof(RE::BGSPackageDataLocation) == 0x20);
		static_assert(sizeof(RE::BGSPackageDataRef) == 0x20);
		static_assert(sizeof(RE::BGSPackageDataFloat) == 0x18);
		static_assert(sizeof(RE::BGSPackageDataTargetSelector) == 0x18);  // one base only: { vptr, data, pointer }
		static_assert(sizeof(RE::BGSPackageDataBool) == 0x10);
		constexpr std::size_t kSecondBase = 0x08;
		constexpr std::size_t kPointer = 0x10;  // from the second base
		constexpr std::size_t kFloat = offsetof(RE::BGSPackageDataFloat, value);

		struct Entry
		{
			Kind                 kind;
			RE::TESPackage*      package{ nullptr };
			RE::TESPackage*      source{ nullptr };
			RE::PackageLocation* location{ nullptr };
			RE::PackageTarget*   target{ nullptr };
			RE::PackageTarget*   spell{ nullptr };      // or the shout, or the kind of weapon
			std::uint8_t*        noDamage{ nullptr };   // bit 1
			float*               minRadius{ nullptr };  // of a follower; for magic, seconds of a cast
			float*               maxRadius{ nullptr };
			RE::FormID           actor{ 0 };
			bool                 used{ false };
			std::uint64_t        retiredAt{ 0 };
		};
		struct Swap
		{
			RE::FormID      actor;
			RE::TESPackage* own;
			RE::TESPackage* standIn;
		};

		std::recursive_mutex g_lock;
		std::vector<Entry>   g_entries;
		std::vector<Swap>    g_swaps;
		std::atomic<bool>    g_hasSwaps{ false };

		std::shared_mutex                  g_ownedLock;
		std::vector<const RE::TESPackage*> g_owned;  // for Owns(): never shrinks

		// The game deletes a "created" package when its last reference goes. This one is ours for good.
		constexpr std::uint32_t kOwnReference = 1;
		constexpr std::uint64_t kReuseDelayMs = 10'000;  // engine job threads may still hold the pointer

		std::uintptr_t VtableOf(const void* a_object) { return *static_cast<const std::uintptr_t*>(a_object); }

		RE::TESCustomPackageData* TemplateData(RE::TESPackage* a_package)
		{
			static const auto vtable = REL::Relocation<std::uintptr_t>{ RE::TESCustomPackageData::VTABLE[0] }.address();
			if (!a_package || !a_package->data || a_package->packData.packType != RE::PACKAGE_TYPE::kPackage ||
				VtableOf(a_package->data) != vtable) {
				return nullptr;
			}
			return static_cast<RE::TESCustomPackageData*>(a_package->data);
		}

		std::int32_t FindInput(const RE::BGSPackageDataList& a_list, std::int8_t a_uid)
		{
			for (std::uint16_t i = 0; a_list.data && a_list.uids && i < a_list.dataSize; ++i) {
				if (a_list.uids[i] == a_uid) return a_list.data[i] ? i : -1;
			}
			return -1;
		}

		// Bitwise copy: these engine objects hold vtables and plain data, and nothing frees ours.
		template <class T>
		T* CloneBytes(const void* a_source, std::size_t a_size = sizeof(T))
		{
			auto* copy = RE::malloc(a_size);
			if (copy) std::memcpy(copy, a_source, a_size);
			return static_cast<T*>(copy);
		}

		// Replaces a pointer input of a_list with a private copy; returns the copy of what it points to.
		template <class Pointee>
		Pointee* OwnPointerInput(RE::BGSPackageDataList& a_list, std::int8_t a_uid, const REL::VariantID& a_vtable,
			std::size_t a_base = kSecondBase)
		{
			const auto index = FindInput(a_list, a_uid);
			if (index < 0) return nullptr;
			const auto input = reinterpret_cast<std::uintptr_t>(a_list.data[index]);
			if (VtableOf(a_list.data[index]) != REL::Relocation<std::uintptr_t>{ a_vtable }.address()) return nullptr;
			const auto* pointee = *reinterpret_cast<Pointee* const*>(input + kPointer);
			if (!pointee) return nullptr;
			auto* own = CloneBytes<Pointee>(pointee);
			auto* object = CloneBytes<std::byte>(reinterpret_cast<const void*>(input - a_base), a_base + kPointer + sizeof(void*));
			if (!own || !object) return nullptr;
			*reinterpret_cast<Pointee**>(object + a_base + kPointer) = own;
			a_list.data[index] = reinterpret_cast<RE::IPackageData*>(object + a_base);
			return own;
		}

		float* OwnFloatInput(RE::BGSPackageDataList& a_list, std::int8_t a_uid)
		{
			const auto index = FindInput(a_list, a_uid);
			if (index < 0 || VtableOf(a_list.data[index]) != REL::Relocation<std::uintptr_t>{ RE::VTABLE_BGSPackageDataFloat[0] }.address()) return nullptr;
			auto* object = CloneBytes<std::byte>(a_list.data[index], sizeof(RE::BGSPackageDataFloat));
			if (!object) return nullptr;
			a_list.data[index] = reinterpret_cast<RE::IPackageData*>(object);
			return reinterpret_cast<float*>(object + kFloat);
		}

		std::uint8_t* OwnBoolInput(RE::BGSPackageDataList& a_list, std::int8_t a_uid)
		{
			const auto index = FindInput(a_list, a_uid);
			if (index < 0 || VtableOf(a_list.data[index]) != REL::Relocation<std::uintptr_t>{ RE::VTABLE_BGSPackageDataBool[0] }.address()) return nullptr;
			auto* object = CloneBytes<std::byte>(a_list.data[index], sizeof(RE::BGSPackageDataBool));
			if (!object) return nullptr;
			a_list.data[index] = reinterpret_cast<RE::IPackageData*>(object);
			return reinterpret_cast<std::uint8_t*>(object + 0x08);
		}

		void SetBool(std::uint8_t* a_input, bool a_value)  // the value is bit 1
		{
			*a_input = static_cast<std::uint8_t>(a_value ? *a_input | 2 : *a_input & ~2);
		}

		// The game gives low ids to new things anew in every save, while our packages live until it is
		// closed. They wait at the top of the range, below the clones (FormJournal).
		void MoveToOwnRange(RE::TESPackage* a_package)
		{
			constexpr RE::FormID kFirst = 0xFF3D0000, kLast = 0xFF3DFFFF;
			static RE::FormID    next = kFirst;
			while (next <= kLast && RE::TESForm::LookupByID(next)) ++next;
			if (next > kLast) return;
			a_package->SetFormID(next, false);
			if (RE::TESForm::LookupByID(next) != a_package) logger::warn("[PackageFactory] a package did not take the id {:08X}", next);
			++next;
		}

		bool Build(Entry& a_entry, RE::FormID a_sourceId)
		{
			auto* source = RE::TESForm::LookupByID<RE::TESPackage>(a_sourceId);
			auto* from = TemplateData(source);
			if (!from || !from->templateParent || !from->procedureTree || !from->data.data || !from->data.uids) return false;

			RE::BGSPackageDataList list = from->data;
			list.data = CloneBytes<RE::IPackageData*>(from->data.data, sizeof(void*) * list.dataSize);
			list.uids = CloneBytes<std::int8_t>(from->data.uids, list.dataSize);
			if (!list.data || !list.uids) return false;
			if (a_entry.kind == Kind::kFollow) {
				a_entry.target = OwnPointerInput<RE::PackageTarget>(list, kUidTarget, RE::VTABLE_BGSPackageDataRef[1]);
				a_entry.minRadius = OwnFloatInput(list, kUidMin);
				a_entry.maxRadius = OwnFloatInput(list, kUidMax);
				if (!a_entry.target || a_entry.target->targType != 0 || !a_entry.minRadius || !a_entry.maxRadius) return false;
			} else if (a_entry.kind == Kind::kUse) {
				a_entry.target = OwnPointerInput<RE::PackageTarget>(list, kUidFurniture, RE::VTABLE_BGSPackageDataRef[1]);
				if (!a_entry.target || a_entry.target->targType != 0) return false;
			} else if (a_entry.kind == Kind::kMagic) {
				a_entry.spell = OwnPointerInput<RE::PackageTarget>(list, kUidSpell, RE::VTABLE_BGSPackageDataTargetSelector[0], 0);
				a_entry.target = OwnPointerInput<RE::PackageTarget>(list, kUidMagicTarget, RE::VTABLE_BGSPackageDataRef[1]);
				a_entry.minRadius = OwnFloatInput(list, kUidCastMin);
				a_entry.maxRadius = OwnFloatInput(list, kUidCastMax);
				if (!a_entry.spell || a_entry.spell->targType != 1 || !a_entry.target || a_entry.target->targType != 0 ||
					!a_entry.minRadius || !a_entry.maxRadius) {
					return false;
				}
				auto* dual = OwnBoolInput(list, kUidDualCast);
				if (!dual) return false;
				SetBool(dual, false);
			} else if (a_entry.kind == Kind::kShout) {
				a_entry.spell = OwnPointerInput<RE::PackageTarget>(list, kUidShout, RE::VTABLE_BGSPackageDataTargetSelector[0], 0);
				a_entry.target = OwnPointerInput<RE::PackageTarget>(list, kUidShoutTarget, RE::VTABLE_BGSPackageDataRef[1]);
				a_entry.location = OwnPointerInput<RE::PackageLocation>(list, kUidPlace, RE::VTABLE_BGSPackageDataLocation[1]);
				if (!a_entry.spell || a_entry.spell->targType != 1 || !a_entry.target || a_entry.target->targType != 0 || !a_entry.location) return false;
			} else if (a_entry.kind == Kind::kWeapon) {
				a_entry.spell = OwnPointerInput<RE::PackageTarget>(list, kUidWeaponType, RE::VTABLE_BGSPackageDataTargetSelector[0], 0);
				a_entry.target = OwnPointerInput<RE::PackageTarget>(list, kUidWeaponTarget, RE::VTABLE_BGSPackageDataRef[1]);
				a_entry.location = OwnPointerInput<RE::PackageLocation>(list, kUidWeaponPlace, RE::VTABLE_BGSPackageDataLocation[1]);
				a_entry.minRadius = OwnFloatInput(list, kUidMinPause);
				a_entry.maxRadius = OwnFloatInput(list, kUidMaxPause);
				a_entry.noDamage = OwnBoolInput(list, kUidNoDamage);
				if (!a_entry.spell || a_entry.spell->targType != 2 || !a_entry.target || a_entry.target->targType != 0 || !a_entry.location ||
					!a_entry.minRadius || !a_entry.maxRadius || !a_entry.noDamage) {
					return false;
				}
			} else {
				a_entry.location = OwnPointerInput<RE::PackageLocation>(list, kUidPlace, RE::VTABLE_BGSPackageDataLocation[1]);
				if (!a_entry.location) return false;
			}

			auto* package = RE::TESPackage::CreatePackage(RE::PACKAGE_TYPE::kPackage);
			auto* to = TemplateData(package);
			if (!to) return false;
			to->data = list;
			to->procedureTree = from->procedureTree;
			to->nameMap = from->nameMap;
			to->templateParent = from->templateParent;
			to->version = from->version;
			to->alwaysRecheckConditions = from->alwaysRecheckConditions;
			package->packData = source->packData;
			package->packSched = source->packSched;
			package->procedureType = source->procedureType;
			package->onBegin.type = source->onBegin.type;
			package->onEnd.type = source->onEnd.type;
			package->onChange.type = source->onChange.type;
			// Already in its loaded form: InitItem would read the pointers above as form ids.
			package->formFlags |= RE::TESForm::RecordFlags::kInitialized;

			MoveToOwnRange(package);
			package->refCount = kOwnReference;
			{
				std::unique_lock lk(g_ownedLock);
				g_owned.push_back(package);
			}

			a_entry.package = package;
			a_entry.source = source;
			return true;
		}

		Entry* Acquire(Kind a_kind, RE::FormID a_sourceId, RE::FormID a_actorId)
		{
			const auto now = ::GetTickCount64();
			for (auto& entry : g_entries) {
				if (entry.kind == a_kind && !entry.used && now - entry.retiredAt > kReuseDelayMs &&
					entry.package->refCount == kOwnReference) {
					if (entry.package->packData.packFlags.any(RE::PACKAGE_DATA::GeneralFlag::kCreated)) {
						logger::warn("[PackageFactory] {:08X} was marked for deletion by the game or another mod; unmarked", entry.package->GetFormID());
						entry.package->packData.packFlags.reset(RE::PACKAGE_DATA::GeneralFlag::kCreated);
					}
					entry.used = true;
					entry.actor = a_actorId;
					return &entry;
				}
			}
			Entry fresh{ .kind = a_kind };
			if (!Build(fresh, a_sourceId)) {
				logger::error("[PackageFactory] vanilla package {:08X} is not in the expected form; nothing was changed", a_sourceId);
				return nullptr;
			}
			fresh.used = true;
			fresh.actor = a_actorId;
			return &g_entries.emplace_back(fresh);
		}

		void SetPlace(Entry& a_entry, const Place& a_place)
		{
			auto& location = *a_entry.location;
			location.rad = a_place.radius;
			location.data.object = nullptr;
			if (a_place.cell) {
				location.locType = RE::PackageLocation::Type::kInCell;
				location.data.object = a_place.cell;
			} else {
				location.locType = RE::PackageLocation::Type::kNearReference;
				location.data.refHandle = a_place.ref;
			}
		}

		bool ReplaceCurrent(RE::FormID a_actorId, const RE::TESPackage* a_from, RE::TESPackage* a_to)
		{
			auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_actorId);
			auto* process = actor ? actor->GetActorRuntimeData().currentProcess : nullptr;
			if (!process) return false;
			auto&               current = process->currentPackage;
			RE::BSSpinLockGuard guard(current.packageLock);
			if (current.package != a_from) return false;
			current.package = a_to;
			return true;
		}
	}

	RE::TESPackage* MakeTravel(RE::FormID a_actorId, const Place& a_place, std::uint8_t a_speed)
	{
		std::scoped_lock lk(g_lock);
		auto*            entry = Acquire(Kind::kTravel, kTravelSource, a_actorId);
		if (!entry) return nullptr;
		SetPlace(*entry, a_place);
		entry->package->packData.packFlags = RE::PACKAGE_DATA::GeneralFlag::kPreferredSpeed;
		entry->package->packData.maxSpeed = static_cast<RE::PACKAGE_DATA::PreferredSpeed>(std::min<std::uint8_t>(a_speed, 3));
		return entry->package;
	}

	RE::TESPackage* MakeSandbox(RE::FormID a_actorId, const Place& a_place)
	{
		std::scoped_lock lk(g_lock);
		auto*            entry = Acquire(Kind::kSandbox, kSandboxSource, a_actorId);
		if (!entry) return nullptr;
		SetPlace(*entry, a_place);
		return entry->package;
	}

	RE::TESPackage* MakeFollow(RE::FormID a_actorId, RE::ObjectRefHandle a_target, float a_min, float a_max)
	{
		std::scoped_lock lk(g_lock);
		auto*            entry = Acquire(Kind::kFollow, kFollowSource, a_actorId);
		if (!entry) return nullptr;
		entry->target->target.object = nullptr;
		entry->target->target.handle = a_target;
		*entry->minRadius = a_min;
		*entry->maxRadius = a_max;
		return entry->package;
	}

	RE::TESPackage* MakeUse(RE::FormID a_actorId, RE::ObjectRefHandle a_furniture)
	{
		std::scoped_lock lk(g_lock);
		auto*            entry = Acquire(Kind::kUse, kUseSource, a_actorId);
		if (!entry) return nullptr;
		entry->target->target.object = nullptr;
		entry->target->target.handle = a_furniture;
		return entry->package;
	}

	RE::TESPackage* MakeMagic(RE::FormID a_actorId, RE::MagicItem* a_spell, RE::ObjectRefHandle a_target, float a_seconds)
	{
		std::scoped_lock lk(g_lock);
		auto*            entry = Acquire(Kind::kMagic, kMagicSource, a_actorId);
		if (!entry) return nullptr;
		entry->spell->target.object = a_spell;
		entry->target->target.object = nullptr;
		if (!a_target) {
			entry->target->targType = 6;  // itself
		} else {
			entry->target->targType = 0;
			entry->target->target.handle = a_target;
		}
		*entry->minRadius = a_seconds;
		*entry->maxRadius = a_seconds;
		entry->package->packData.packFlags = RE::PACKAGE_DATA::GeneralFlag::kNone;  // the source runs once a day
		return entry->package;
	}

	RE::TESPackage* MakeShout(RE::FormID a_actorId, RE::TESShout* a_shout, RE::ObjectRefHandle a_target)
	{
		std::scoped_lock lk(g_lock);
		auto*            entry = Acquire(Kind::kShout, kShoutSource, a_actorId);
		if (!entry) return nullptr;
		entry->spell->target.object = a_shout;
		entry->target->target.object = nullptr;
		entry->target->targType = static_cast<std::int8_t>(a_target ? 0 : 6);
		if (a_target) entry->target->target.handle = a_target;
		entry->location->locType = RE::PackageLocation::Type::kNearSelf;
		entry->location->data.object = nullptr;
		entry->location->rad = 0;
		return entry->package;
	}

	RE::TESPackage* MakeWeapon(RE::FormID a_actorId, RE::ObjectRefHandle a_target, bool a_ranged, bool a_damage, float a_pause)
	{
		constexpr std::uint32_t kMelee = 0x13;
		constexpr std::uint32_t kRanged = 0x14;

		std::scoped_lock lk(g_lock);
		auto*            entry = Acquire(Kind::kWeapon, kWeaponSource, a_actorId);
		if (!entry) return nullptr;
		entry->spell->target.object = nullptr;
		entry->spell->target.objType = static_cast<RE::PACKAGE_OBJECT_TYPE>(a_ranged ? kRanged : kMelee);
		entry->target->target.object = nullptr;
		entry->target->target.handle = a_target;
		entry->location->data.object = nullptr;
		if (a_ranged) {  // shoots from where it stands; for a blade it walks up
			entry->location->locType = RE::PackageLocation::Type::kNearSelf;
			entry->location->rad = 64;
		} else {
			entry->location->locType = RE::PackageLocation::Type::kNearReference;
			entry->location->data.refHandle = a_target;
			entry->location->rad = 96;
		}
		*entry->minRadius = a_pause;
		*entry->maxRadius = a_pause;
		SetBool(entry->noDamage, !a_damage);
		// The source is for daytime only.
		if (const auto* always = RE::TESForm::LookupByID<RE::TESPackage>(kMagicSource)) entry->package->packSched = always->packSched;
		return entry->package;
	}

	void Retire(RE::TESPackage* a_package)
	{
		std::scoped_lock lk(g_lock);
		for (auto& entry : g_entries) {
			if (entry.package == a_package) {
				entry.used = false;
				entry.retiredAt = ::GetTickCount64();
			}
		}
	}

	bool Owns(const RE::TESPackage* a_package)
	{
		std::shared_lock lk(g_ownedLock);
		return std::ranges::find(g_owned, a_package) != g_owned.end();
	}

	void BeforeSave()
	{
		std::scoped_lock lk(g_lock);
		AfterSave();
		for (const auto& entry : g_entries) {
			if (entry.actor && ReplaceCurrent(entry.actor, entry.package, entry.source)) {
				g_swaps.push_back({ entry.actor, entry.package, entry.source });
			}
		}
		g_hasSwaps.store(!g_swaps.empty(), std::memory_order_release);
	}

	void AfterSave()
	{
		std::scoped_lock lk(g_lock);
		for (const auto& swap : g_swaps) ReplaceCurrent(swap.actor, swap.standIn, swap.own);
		ForgetSwaps();
	}

	bool HasSwaps() { return g_hasSwaps.load(std::memory_order_acquire); }

	void ForgetSwaps()
	{
		std::scoped_lock lk(g_lock);
		g_swaps.clear();
		g_hasSwaps.store(false, std::memory_order_release);
	}
}
