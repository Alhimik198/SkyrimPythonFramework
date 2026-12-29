// SPDX-License-Identifier: GPL-3.0-or-later
//
// Reversible NPC control. Parts of this file are adapted from:
//   APMF / Harbinger  https://github.com/marthofdoom/APMF  (MIT, Copyright (c) 2026 marth)
//     package offer (Character vfunc 0x49), KeepOffset stand-still, target pin, StartCombat
//     re-entry deny, combat behaviour tree deny pair, sneak inputs, verified ids and offsets,
//     the blocked way (Movement Blocked package) and who stands in it.
//   PKID - Runtime NPC AI Package Distributor  (GPL-3.0-or-later, Copyright (C) 2026 destorydream)
//     base NPC package list rewrite with a snapshot, voice type swap.
//   Horde  https://github.com/heathbrownkeyworks/Horde  (GPL-3.0-or-later, Copyright (c) 2026 Heath Brown)
//     editor-location home with capture and restore.
// Full notices: THIRD_PARTY_NOTICES.md.

#include "Engine/NpcControl.h"

#include <numbers>

#include "Core/Diagnostics.h"
#include "Engine/EngineClass.h"
#include "Engine/EventBridge.h"
#include "Engine/GameThreadDispatcher.h"
#include "Engine/ObjectHandle.h"
#include "Engine/PackageFactory.h"
#include "Engine/PackageKind.h"
#include "Engine/SaveRules.h"

#include <intrin.h>
#include <set>

namespace SPF::Engine
{
	namespace
	{
		std::uint64_t NowMs() noexcept { return ::GetTickCount64(); }

		enum class Guard : std::uint8_t
		{
			kNatural,
			kEssential,
			kProtected,
			kNeither
		};

		// ------------------------------------------------------------------
		// Hot state: read by engine job threads inside hooks.
		// ------------------------------------------------------------------
		struct Hot
		{
			RE::TESPackage* package{ nullptr };
			RE::ActorHandle pin{};
			std::uint64_t   blockUntil{ 0 };
			std::uint32_t   deny{ 0 };
			bool            sneak{ false };
			Guard           guard{ Guard::kNatural };
			RE::FormID      guardBase{ 0 };  // form ids of deleted references are used again

			bool Empty() const { return !package && !pin && !blockUntil && !deny && !sneak && guard == Guard::kNatural; }
		};
		std::shared_mutex                   g_hotLock;
		std::unordered_map<RE::FormID, Hot> g_hot;
		std::atomic<std::uint32_t>          g_hotCount{ 0 };  // hooks leave at once while it is 0

		bool ReadHot(const RE::Actor* a_actor, Hot& a_out)
		{
			if (!a_actor || g_hotCount.load(std::memory_order_acquire) == 0) return false;
			std::shared_lock lk(g_hotLock);
			const auto       it = g_hot.find(a_actor->GetFormID());
			if (it == g_hot.end()) return false;
			a_out = it->second;
			return true;
		}

		template <class F>
		void EditHot(RE::FormID a_id, F&& a_fn)
		{
			std::unique_lock lk(g_hotLock);
			auto&            hot = g_hot[a_id];
			a_fn(hot);
			if (hot.Empty()) g_hot.erase(a_id);
			g_hotCount.store(static_cast<std::uint32_t>(g_hot.size()), std::memory_order_release);
		}

		// ------------------------------------------------------------------
		// Cold state: owners and original values. Never touched by hooks, so engine calls that
		// re-enter them may be made while it is locked.
		// ------------------------------------------------------------------
		struct Home
		{
			RE::FormID   form{ 0 };
			RE::NiPoint3 pos;
			float        rot{ 0.0f };
		};
		struct Value
		{
			float       delta{ 0.0f };
			std::string owner;
		};
		struct Marker  // an XMarker placed for a destination that is only a point
		{
			RE::FormID   id{ 0 };
			RE::NiPoint3 pos;
		};
		struct Order
		{
			RE::TESPackage*           package{ nullptr };
			std::optional<Marker>     marker;
			bool                      travel{ false };  // the rest is for travel only
			bool                      arrived{ false };
			RE::FormID                destination{ 0 };
			bool                      toCell{ false };
			bool                      furniture{ false };
			NpcControl::TravelOptions options;
			float                     elapsed{ 0.0f };
			float                     still{ 0.0f };
			RE::NiPoint3              lastPos;
			float                     blocked{ 0.0f };   // seconds the engine says "cannot get through"
			float                     foreign{ 0.0f };   // seconds another package runs instead
			bool                      reminded{ false };
			RE::FormID                blocker{ 0 };      // who stood in the way
			nlohmann::json            instead;           // the package that won
		};
		struct Turn
		{
			RE::FormID    target{ 0 };  // 0 = the point
			float         x{ 0.0f };
			float         y{ 0.0f };
			std::uint64_t until{ 0 };
			std::string   owner;
			float         side{ 0.0f };  // +1 / -1: the way it turns now
		};
		struct Cold
		{
			std::optional<Turn>                  turn;
			std::optional<Order>                 order;
			std::map<std::uint32_t, std::string> owners;  // Facet -> owner
			bool                                 sneakWas{ false };
			std::optional<Home>                  home;
			std::map<std::uint32_t, Value>       values;  // ActorValue -> applied delta
			RE::FormID                           kind{ 0 };  // KindOf the actor
		};
		struct BasePackages
		{
			std::vector<RE::TESPackage*> original;
			std::string                  owner;
		};
		struct BaseVoice
		{
			RE::BGSVoiceType* original{ nullptr };
			std::string       owner;
		};
		struct Undo  // read from a cosave, form ids already resolved
		{
			RE::FormID                     actor{ 0 };
			bool                           package{ false };  // was following an order: pick a package anew
			std::optional<Marker>          marker;            // set alone: delete this marker
			bool                           movement{ false };
			bool                           sneak{ false };
			std::optional<Home>            home;
			std::map<std::uint32_t, float> values;
			RE::FormID                     kind{ 0 };       // KindOf the actor
			float                          since{ -1.0f };  // day of the game, -1 = not known

			bool Empty() const { return !marker && !package && !movement && !sneak && !home && values.empty(); }
		};

		std::recursive_mutex                         g_coldLock;
		std::unordered_map<RE::FormID, Cold>         g_cold;
		std::unordered_map<RE::FormID, BasePackages> g_basePackages;
		std::unordered_map<RE::FormID, BaseVoice>    g_baseVoices;
		std::vector<Undo>                            g_pending;
		std::atomic<bool>                            g_pendingLive{ false };  // retry from OnFrame
		constexpr RE::FormID                         kPlayerId = 0x14;
		bool                                         g_playerOrders = false;   // the player can be given orders
		std::atomic<bool>                            g_playerDriven{ false };  // and has one now
		std::atomic<bool>                            g_travelling{ false };   // OnFrame watches the orders
		std::atomic<bool>                            g_turning{ false };
		constexpr float                              kTurnedEnough = 0.12f;  // 7 degrees
		constexpr std::uint64_t                      kTurnTimeoutMs = 5'000;
		std::uint64_t                                g_lastWatch{ 0 };

		// ------------------------------------------------------------------
		// Version gate and vtable checks
		// ------------------------------------------------------------------
		// Raw ids and offsets below were verified by APMF on these builds only.
		bool IsVerifiedRuntime()
		{
			if (REL::Module::IsVR()) return false;
			const auto v = REL::Module::get().version();
			return (v[0] == 1 && v[1] == 5 && v[2] == 97) ||
			       (v[0] == 1 && v[1] == 6 && (v[2] == 1170 || v[2] == 1179));
		}

		bool VtableNames(std::uintptr_t a_vtable, std::string_view a_part)
		{
			const auto* name = VtableClassName(a_vtable);
			return name && std::string_view(name).find(a_part) != std::string_view::npos;
		}

		// ------------------------------------------------------------------
		// Package override: the engine asks each actor for its current alias package before it
		// looks at the base NPC's list. Answering with ours needs no quest record.
		// ------------------------------------------------------------------
		template <int N>  // 0 = NPCs, 1 = the player while the AI drives them
		struct AliasPackageHook
		{
			static RE::TESPackage* thunk(RE::Actor* a_this)
			{
				auto* result = func(a_this);
				Hot   hot;
				return ReadHot(a_this, hot) && hot.package ? hot.package : result;
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// ------------------------------------------------------------------
		// Package deletion guard. A package deleted while an NPC still runs it crashes the game in its
		// next AI update. Packages of ours, and those a controlled NPC still runs, are kept instead
		// (a leak of a few hundred bytes), and the log names who was deleting them.
		// ------------------------------------------------------------------
		RE::FormID ControlledUserOf(const RE::TESPackage* a_package)
		{
			if (g_hotCount.load(std::memory_order_acquire) == 0) return 0;
			std::vector<RE::FormID> ids;
			{
				std::shared_lock lk(g_hotLock);
				for (const auto& [id, hot] : g_hot) {
					if (hot.package) ids.push_back(id);
				}
			}
			for (const auto id : ids) {
				const auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
				const auto* process = actor ? actor->GetActorRuntimeData().currentProcess : nullptr;
				if (!process) continue;
				if (process->currentPackage.package == a_package ||
					(process->middleHigh && process->middleHigh->runOncePackage.package == a_package)) {
					return id;
				}
			}
			return 0;
		}

		std::string CallerChain()
		{
			std::array<void*, 14> frames{};
			const auto            count = ::RtlCaptureStackBackTrace(2, static_cast<DWORD>(frames.size()), frames.data(), nullptr);
			std::string           out;
			for (std::size_t i = 0; i < count; ++i) {
				HMODULE module = nullptr;
				char    path[MAX_PATH]{};
				if (!::GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
						static_cast<LPCSTR>(frames[i]), &module) ||
					!::GetModuleFileNameA(module, path, MAX_PATH)) {
					continue;
				}
				std::string_view name{ path };
				if (const auto slash = name.find_last_of('\\'); slash != std::string_view::npos) name.remove_prefix(slash + 1);
				out += std::format("{}{}+{:X}", out.empty() ? "" : " < ", name,
					reinterpret_cast<std::uintptr_t>(frames[i]) - reinterpret_cast<std::uintptr_t>(module));
			}
			return out;
		}

		struct DeletePackageHook
		{
			static void* thunk(RE::TESPackage* a_this, std::uint32_t a_flags)
			{
				const bool ours = PackageFactory::Owns(a_this);
				const auto user = ours ? 0 : ControlledUserOf(a_this);
				if (!ours && user == 0) return func(a_this, a_flags);

				static std::atomic<std::uint32_t> reports{ 0 };
				if (reports.fetch_add(1, std::memory_order_relaxed) < 20) {
					try {
						logger::warn("[NpcControl] kept a package from deletion: {:08X}, {}, type {}, flags {:X}, refs {}; by {}",
							a_this->GetFormID(), ours ? std::string("made by SPF") : std::format("still run by {:08X}", user),
							static_cast<std::uint32_t>(a_this->packData.packType.underlying()),
							static_cast<std::uint32_t>(a_this->packData.packFlags.underlying()),
							static_cast<std::uint32_t>(a_this->refCount), CallerChain());
					} catch (...) {
					}
				}
				return a_this;
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// ------------------------------------------------------------------
		// Sneak: the engine's own update compares what the actor should do with what it does.
		// Setting its two inputs right before that makes the NPC really sneak (body and detection).
		// ------------------------------------------------------------------
		constexpr std::uint32_t kForceSneakBit = 1u << 2;

		std::atomic_ref<std::uint32_t> ActorState2Bits(RE::Actor* a_actor)
		{
			return std::atomic_ref<std::uint32_t>(
				*reinterpret_cast<std::uint32_t*>(&a_actor->AsActorState()->actorState2));
		}

		void ClearSneakInputs(RE::Actor* a_actor, bool a_wasForced)
		{
			if (!a_wasForced) ActorState2Bits(a_actor).fetch_and(~kForceSneakBit);
			if (auto* cc = a_actor->GetActorRuntimeData().combatController) {
				cc->stance = RE::CombatController::COMBAT_STANCE::None;
			}
		}

		// The engine copies both flags from the root of the NPC's template chain on every update.
		void ApplyGuard(RE::Actor* a_actor, const Hot& a_hot)
		{
			if (a_hot.guard == Guard::kNatural) return;
			const auto* base = a_actor->GetActorBase();
			if (!base || base->GetFormID() != a_hot.guardBase) return;
			auto& flags = a_actor->GetActorRuntimeData().boolFlags;
			flags.set(a_hot.guard == Guard::kEssential, RE::Actor::BOOL_FLAGS::kEssential);
			flags.set(a_hot.guard == Guard::kProtected, RE::Actor::BOOL_FLAGS::kProtected);
		}

		// Death looks at the base NPC, not at the copy in the actor. The base is shared with other NPCs,
		// so the flags are changed there only while the engine works on this one actor.
		class GuardScope
		{
		public:
			explicit GuardScope(RE::Actor* a_actor)
			{
				Hot hot;
				if (!ReadHot(a_actor, hot) || hot.guard == Guard::kNatural) return;
				auto* base = a_actor->GetActorBase();
				if (!base || base->GetFormID() != hot.guardBase) return;
				actor_ = a_actor;
				hot_ = hot;
				ApplyGuard(actor_, hot_);
				using Flag = RE::ACTOR_BASE_DATA::Flag;
				for (auto* npc = base; npc && count_ < saved_.size(); npc = npc->baseTemplateForm ? npc->baseTemplateForm->As<RE::TESNPC>() : nullptr) {
					auto& flags = npc->actorData.actorBaseFlags;
					saved_[count_++] = { npc, flags.all(Flag::kEssential), flags.all(Flag::kProtected) };
					flags.set(hot_.guard == Guard::kEssential, Flag::kEssential);
					flags.set(hot_.guard == Guard::kProtected, Flag::kProtected);
				}
			}
			~GuardScope()
			{
				while (count_ > 0) {
					const auto& was = saved_[--count_];
					was.npc->actorData.actorBaseFlags.set(was.essential, RE::ACTOR_BASE_DATA::Flag::kEssential);
					was.npc->actorData.actorBaseFlags.set(was.protect, RE::ACTOR_BASE_DATA::Flag::kProtected);
				}
				if (actor_) ApplyGuard(actor_, hot_);
			}
			GuardScope(const GuardScope&) = delete;
			GuardScope& operator=(const GuardScope&) = delete;

		private:
			struct Saved
			{
				RE::TESNPC* npc;
				bool        essential;
				bool        protect;
			};
			RE::Actor*           actor_{ nullptr };
			Hot                  hot_;
			std::array<Saved, 8> saved_{};
			std::size_t          count_{ 0 };
		};

		struct UpdateHook
		{
			static void thunk(RE::Actor* a_this, float a_delta)
			{
				const GuardScope guard(a_this);
				Hot              hot;
				if (ReadHot(a_this, hot) && hot.sneak) {
					ActorState2Bits(a_this).fetch_or(kForceSneakBit);
					if (auto* cc = a_this->GetActorRuntimeData().combatController) {
						cc->stance = RE::CombatController::COMBAT_STANCE::Sneak;
					}
				}
				func(a_this, a_delta);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// Every death ends here, whichever way the engine came to it. The checks before it read flags
		// that the engine rewrites, so the last word is ours.
		struct KillHook
		{
			static void thunk(RE::Actor* a_this, RE::Actor* a_attacker, float a_damage, bool a_sendEvent, bool a_ragdoll)
			{
				Hot hot;
				if (!ReadHot(a_this, hot) || hot.guard == Guard::kNatural || hot.guard == Guard::kNeither ||
					(hot.guard == Guard::kProtected && a_attacker && a_attacker->IsPlayerRef())) {
					func(a_this, a_attacker, a_damage, a_sendEvent, a_ragdoll);
					return;
				}
				const auto* base = a_this->GetActorBase();
				if (!base || base->GetFormID() != hot.guardBase) {  // a reused temporary id
					logger::warn("[NpcControl] {:08X} dies: its base {:08X} is not the protected {:08X}", a_this->GetFormID(),
						base ? base->GetFormID() : 0, hot.guardBase);
					func(a_this, a_attacker, a_damage, a_sendEvent, a_ragdoll);
					return;
				}
				ApplyGuard(a_this, hot);
				auto*       values = a_this->AsActorValueOwner();
				const float health = values->GetActorValue(RE::ActorValue::kHealth);
				const float floor = std::max(1.0f, values->GetPermanentActorValue(RE::ActorValue::kHealth) * 0.1f);
				if (health < floor) {
					values->RestoreActorValue(RE::ActorValue::kHealth, floor - health);
				}
				static std::atomic<std::uint64_t> next{ 0 };
				if (const auto now = NowMs(); now >= next.exchange(now + 1000)) {
					logger::info("[NpcControl] {:08X} is kept alive (health was {:.0f})", a_this->GetFormID(), health);
				}
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// ------------------------------------------------------------------
		// Combat block: Actor::StartCombat first asks IsDead(true) about the actor itself. Only that
		// one call (matched by return address) is answered "dead", so the fight never starts.
		// ------------------------------------------------------------------
		std::uintptr_t g_selfCheckReturn = 0;

		struct IsDeadHook
		{
			static bool thunk(RE::Actor* a_this, bool a_notEssential)
			{
				const bool dead = func(a_this, a_notEssential);
				if (dead || reinterpret_cast<std::uintptr_t>(_ReturnAddress()) != g_selfCheckReturn) return dead;
				Hot hot;
				return ReadHot(a_this, hot) && hot.blockUntil > NowMs();
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// ------------------------------------------------------------------
		// Target pin: replaces the combat AI's own pick, only among targets its group already has.
		// ------------------------------------------------------------------
		bool GroupHasTarget(RE::CombatGroup* a_group, const RE::ActorHandle& a_target, bool a_allowLost)
		{
			if (!a_group) return false;
			RE::BSReadLockGuard guard(a_group->lock);
			for (const auto& t : a_group->targets) {
				if (t.targetHandle == a_target) {
					return a_allowLost || t.flags.none(RE::CombatTarget::Flags::kTargetLost);
				}
			}
			return false;
		}

		void AnswerSelection(void* a_self, std::uint32_t* a_out)
		{
			if (!a_self || !a_out || *a_out == 0 || g_hotCount.load(std::memory_order_acquire) == 0) return;
			// CombatTargetSelector: +0x10 = the combat controller.
			auto* cc = *reinterpret_cast<RE::CombatController* const*>(reinterpret_cast<std::uintptr_t>(a_self) + 0x10);
			if (!cc) return;
			const auto attacker = cc->attackerHandle.get();
			Hot        hot;
			if (!ReadHot(attacker.get(), hot) || !hot.pin) return;
			const auto target = hot.pin.get();
			if (!target || target->IsDead() || target->IsDisabled() || !target->Is3DLoaded()) return;
			if (GroupHasTarget(cc->combatGroup, hot.pin, false)) *a_out = hot.pin.native_handle();
		}

		template <int N>
		struct SelectTargetHook
		{
			static std::uint32_t* thunk(void* a_self, std::uint32_t* a_out)
			{
				auto* result = func(a_self, a_out);
				AnswerSelection(a_self, result);
				return result;
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// ------------------------------------------------------------------
		// Combat action deny. Each action is a leaf of the combat behaviour tree. act() (slot 2) and
		// pop() (slot 3) push and pop the leaf's data, so a denied leaf must run both halves of the
		// engine's own ForceFail node instead of its own; mixing them corrupts the tree's stack.
		// ------------------------------------------------------------------
		using Act_t = void* (*)(void* a_node, void* a_thread);
		using Pop_t = void (*)(void* a_node, void* a_thread);

		struct LeafDef
		{
			const char*    rtti;
			REL::VariantID vtable;
			std::uint32_t  actions;
		};
		constexpr std::array kLeaves{
			LeafDef{ "VCombatBehaviorAttack@@", REL::VariantID(266747, 213789, 0), NpcControl::kMelee },
			LeafDef{ "VCombatBehaviorAttackLow@@", REL::VariantID(266654, 213640, 0), NpcControl::kMelee },
			LeafDef{ "VCombatBehaviorBash@@", REL::VariantID(265986, 212595, 0), NpcControl::kMelee },
			LeafDef{ "VCombatBehaviorSpecialAttack@@", REL::VariantID(266746, 213776, 0), NpcControl::kMelee },
			LeafDef{ "VCombatBehaviorAttackFromCover@@", REL::VariantID(267194, 214395, 0),
				NpcControl::kMelee | NpcControl::kRanged },
			LeafDef{ "VCombatBehaviorRangedAttack@@", REL::VariantID(256699, 205304, 0), NpcControl::kRanged },
			LeafDef{ "VCombatBehaviorCastImmediateSpell@@", REL::VariantID(266705, 213720, 0), NpcControl::kSpell },
			LeafDef{ "VCombatBehaviorCastImmediateSpell@@", REL::VariantID(266704, 213718, 0), NpcControl::kSpell },
			LeafDef{ "VCombatBehaviorCastConcentrationSpell@@", REL::VariantID(266707, 213735, 0), NpcControl::kSpell },
			LeafDef{ "VCombatBehaviorCastConcentrationSpell@@", REL::VariantID(266706, 213733, 0), NpcControl::kSpell },
			LeafDef{ "VCombatBehaviorPrepareDualCast@@", REL::VariantID(266703, 213705, 0), NpcControl::kSpell },
			LeafDef{ "VCombatBehaviorCastShout@@", REL::VariantID(267116, 214280, 0), NpcControl::kShout },
			LeafDef{ "VCombatBehaviorBlock@@", REL::VariantID(265987, 212608, 0), NpcControl::kBlock },
			LeafDef{ "VCombatBehaviorBlockAttack@@", REL::VariantID(265985, 212582, 0), NpcControl::kBlock },
			LeafDef{ "VCombatBehaviorDrinkPotion@@", REL::VariantID(267213, 214430, 0), NpcControl::kPotion },
			LeafDef{ "VCombatBehaviorGroundAttack@@", REL::VariantID(266622, 213525, 0), NpcControl::kFlight },
			LeafDef{ "VCombatBehaviorFlyingAttack@@", REL::VariantID(266626, 213577, 0), NpcControl::kFlight },
			LeafDef{ "VCombatBehaviorDiveBomb@@", REL::VariantID(266624, 213551, 0), NpcControl::kFlight },
			LeafDef{ "VCombatBehaviorPerchAttack@@", REL::VariantID(266625, 213564, 0), NpcControl::kFlight }
		};
		constexpr REL::VariantID kForceFailVtable(267085, 214228, 0);

		struct Leaf
		{
			std::uintptr_t act{ 0 };
			std::uintptr_t pop{ 0 };
			std::uint32_t  actions{ 0 };
		};
		std::unordered_map<std::uintptr_t, Leaf> g_leaves;  // filled before the first slot is written
		Act_t                                    g_failAct = nullptr;
		Pop_t                                    g_failPop = nullptr;

		// The runner pops a node right after its act() on the same thread.
		thread_local void* t_deniedNode = nullptr;
		thread_local void* t_deniedThread = nullptr;

		RE::NiPointer<RE::Actor> DeliberatingActor(void* a_thread)
		{
			if (!a_thread) return nullptr;
			// thread+0x158 = behaviour controller, +0x20 = its CombatController (the engine's own path).
			const auto owner = *reinterpret_cast<const std::uintptr_t*>(reinterpret_cast<std::uintptr_t>(a_thread) + 0x158);
			if (!owner) return nullptr;
			auto* cc = *reinterpret_cast<RE::CombatController* const*>(owner + 0x20);
			if (!cc) return nullptr;
			auto actor = cc->attackerHandle.get();
			return actor && actor->GetFormType() == RE::FormType::ActorCharacter ? actor : nullptr;
		}

		void* LeafAct(void* a_node, void* a_thread)
		{
			const auto& leaf = g_leaves.find(*reinterpret_cast<const std::uintptr_t*>(a_node))->second;
			if (g_hotCount.load(std::memory_order_acquire) != 0) {
				Hot        hot;
				const auto actor = DeliberatingActor(a_thread);
				if (ReadHot(actor.get(), hot) && (hot.deny & leaf.actions) != 0) {
					t_deniedNode = a_node;
					t_deniedThread = a_thread;
					g_failAct(a_node, a_thread);
					return a_thread;
				}
			}
			return reinterpret_cast<Act_t>(leaf.act)(a_node, a_thread);
		}

		void LeafPop(void* a_node, void* a_thread)
		{
			const bool denied = t_deniedNode == a_node && t_deniedThread == a_thread;
			t_deniedNode = nullptr;
			t_deniedThread = nullptr;
			if (denied) {
				g_failPop(a_node, a_thread);
				return;
			}
			const auto& leaf = g_leaves.find(*reinterpret_cast<const std::uintptr_t*>(a_node))->second;
			reinterpret_cast<Pop_t>(leaf.pop)(a_node, a_thread);
		}

		bool InstallActionDeny()
		{
			REL::Relocation<std::uintptr_t> failVt{ kForceFailVtable };
			if (!VtableNames(failVt.address(), "VCombatBehaviorForceFail@@")) return false;
			for (const auto& def : kLeaves) {
				if (!VtableNames(REL::Relocation<std::uintptr_t>{ def.vtable }.address(), def.rtti)) {
					logger::error("[NpcControl] combat leaf '{}' not found at its vtable", def.rtti);
					return false;
				}
			}
			const auto* failSlots = reinterpret_cast<const std::uintptr_t*>(failVt.address());
			g_failAct = reinterpret_cast<Act_t>(failSlots[2]);
			g_failPop = reinterpret_cast<Pop_t>(failSlots[3]);
			for (const auto& def : kLeaves) {
				const auto  vt = REL::Relocation<std::uintptr_t>{ def.vtable }.address();
				const auto* slots = reinterpret_cast<const std::uintptr_t*>(vt);
				g_leaves[vt] = Leaf{ slots[2], slots[3], def.actions };
			}
			for (const auto& def : kLeaves) {
				REL::Relocation<std::uintptr_t> vt{ def.vtable };
				// pop first: an act() of ours must never meet the node's own pop().
				vt.write_vfunc(3, LeafPop);
				vt.write_vfunc(2, LeafAct);
			}
			return true;
		}

		// ------------------------------------------------------------------
		// Movement natives (ids verified by APMF; not bound by CommonLib)
		// ------------------------------------------------------------------
		void NativeSetDontMove(RE::Actor* a_actor, bool a_dontMove)
		{
			using func_t = void (*)(RE::Actor*, bool);
			static REL::Relocation<func_t> func{ RELOCATION_ID(36490, 37489) };
			func(a_actor, a_dontMove);
		}

		void NativeKeepOffset(RE::Actor* a_actor, const RE::ActorHandle& a_target, const RE::NiPoint3& a_offset,
			float a_catchUp, float a_follow, float a_turn = 0.0f)
		{
			using func_t = void (*)(RE::Actor*, const RE::ActorHandle&, const RE::NiPoint3&, const RE::NiPoint3&, float, float);
			static REL::Relocation<func_t> func{ RELOCATION_ID(36870, 37894) };
			const RE::NiPoint3             angle{ 0.0f, 0.0f, a_turn };
			func(a_actor, a_target, a_offset, angle, a_catchUp, a_follow);
		}

		void NativeClearKeepOffset(RE::Actor* a_actor)
		{
			using func_t = void (*)(RE::Actor*);
			static REL::Relocation<func_t> func{ RELOCATION_ID(36871, 37895) };
			func(a_actor);
		}

		void EmitTurnEnd(RE::FormID a_id, const char* a_result, float a_left, const std::string& a_owner)
		{
			EventBridge::GetSingleton()->EmitSyntheticEvent("npc_turn_end", "native",
				nlohmann::json{ { "actor_id", a_id }, { "result", a_result },
					{ "degrees_left", a_left * 180.0f / std::numbers::pi_v<float> }, { "owner", a_owner } });
		}

		// Another movement order, or a release, takes over: whoever waits for the turn must hear it.
		void CancelTurn(RE::FormID a_id, Cold& a_cold)
		{
			if (!a_cold.turn) return;
			const auto owner = a_cold.turn->owner;
			a_cold.turn.reset();
			EmitTurnEnd(a_id, "cancelled", 0.0f, owner);
		}

		void ReleaseMovement(RE::Actor* a_actor)
		{
			NativeClearKeepOffset(a_actor);
			NativeSetDontMove(a_actor, false);
		}

		// ------------------------------------------------------------------
		// Helpers (game thread, g_coldLock held)
		// ------------------------------------------------------------------
		RE::Actor* ControllableNpc(RE::FormID a_id)
		{
			auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_id);
			return actor && !actor->IsDeleted() && !actor->IsPlayerRef() ? actor : nullptr;
		}

		// Orders (the "package" facet) also work on the player, whom the AI drives meanwhile.
		RE::Actor* Orderable(RE::FormID a_id)
		{
			return a_id == kPlayerId && g_playerOrders ? RE::PlayerCharacter::GetSingleton() : ControllableNpc(a_id);
		}

		void DrivePlayer(bool a_drive)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (player && g_playerDriven.exchange(a_drive) != a_drive) player->SetAIDriven(a_drive);
		}

		void Reevaluate(RE::Actor* a_actor, bool a_immediate = true)
		{
			if (a_actor && !a_actor->IsDead() && !a_actor->IsDisabled() && a_actor->GetActorRuntimeData().currentProcess) {
				a_actor->EvaluatePackage(a_immediate, false);
			}
		}

		void ReevaluateBase(const RE::TESNPC* a_base)
		{
			std::vector<RE::Actor*> actors;
			if (auto* lists = RE::ProcessLists::GetSingleton()) {
				lists->ForEachHighActor([&](RE::Actor* a_actor) {
					if (a_actor && a_actor->GetActorBase() == a_base) actors.push_back(a_actor);
					return RE::BSContainer::ForEachResult::kContinue;
				});
			}
			for (auto* actor : actors) Reevaluate(actor);
		}

		std::vector<RE::TESPackage*> ReadPackages(RE::TESNPC* a_base)
		{
			std::vector<RE::TESPackage*> out;
			for (auto* pkg : a_base->aiPackages.packages) {
				if (pkg) out.push_back(pkg);
			}
			return out;
		}

		void WritePackages(RE::TESNPC* a_base, const std::vector<RE::TESPackage*>& a_packages)
		{
			auto& list = a_base->aiPackages.packages;
			list.clear();
			// push_front in reverse: index 0 stays the highest priority.
			for (auto it = a_packages.rbegin(); it != a_packages.rend(); ++it) list.push_front(*it);
		}

		void WriteHome(RE::Actor* a_actor, const Home& a_home)
		{
			auto* form = a_home.form ? RE::TESForm::LookupByID(a_home.form) : nullptr;
			if (a_home.form && !form) return;
			auto& rt = a_actor->GetActorRuntimeData();
			rt.editorLocForm = form;
			rt.editorLocCoord = a_home.pos;
			rt.editorLocRot = a_home.rot;
		}

		void AddPermanent(RE::Actor* a_actor, std::uint32_t a_av, float a_delta)
		{
			if (a_delta != 0.0f) {
				a_actor->AsActorValueOwner()->ModActorValue(
					RE::ACTOR_VALUE_MODIFIER::kPermanent, static_cast<RE::ActorValue>(a_av), a_delta);
			}
		}

		void RestoreBasePackages(RE::FormID a_baseId, bool a_live)
		{
			const auto it = g_basePackages.find(a_baseId);
			if (it == g_basePackages.end()) return;
			if (auto* base = RE::TESForm::LookupByID<RE::TESNPC>(a_baseId)) {
				WritePackages(base, it->second.original);
				if (a_live) ReevaluateBase(base);
			}
			g_basePackages.erase(it);
		}

		void RestoreBaseVoice(RE::FormID a_baseId)
		{
			const auto it = g_baseVoices.find(a_baseId);
			if (it == g_baseVoices.end()) return;
			if (auto* base = RE::TESForm::LookupByID<RE::TESNPC>(a_baseId)) base->voiceType = it->second.original;
			g_baseVoices.erase(it);
		}

		// ------------------------------------------------------------------
		// Orders
		// ------------------------------------------------------------------
		constexpr RE::FormID kXMarker = 0x0000003B;
		constexpr float      kStuckSeconds = 20.0f;
		constexpr float      kStuckDistance = 32.0f;
		constexpr float      kBlockedSeconds = 3.0f;          // a closed gate, a wall of things
		constexpr float      kBlockedByPersonSeconds = 8.0f;  // people usually step aside
		constexpr float      kForeignRemind = 2.0f;           // ask the engine once more
		constexpr float      kForeignSeconds = 8.0f;

		// False when the marker is not in memory now.
		bool DeleteMarker(const Marker& a_marker)
		{
			auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(a_marker.id);
			if (!ref) return false;
			const auto* base = ref->GetBaseObject();
			// Temporary ids are reused: touch only our own marker.
			if (base && base->GetFormID() == kXMarker && !ref->IsDeleted() &&
				ref->GetPosition().GetDistance(a_marker.pos) < 1.0f) {
				ref->Disable();
				ref->SetDelete(true);
			}
			return true;
		}

		// Placement from APMF: the point has to be in the loaded area the NPC is in.
		RE::TESObjectREFR* PlaceMarker(RE::Actor* a_actor, const RE::NiPoint3& a_point)
		{
			auto* data = RE::TESDataHandler::GetSingleton();
			auto* tes = RE::TES::GetSingleton();
			auto* base = RE::TESForm::LookupByID<RE::TESBoundObject>(kXMarker);
			auto* cell = a_actor->GetParentCell();
			if (!data || !tes || !base || !cell || !cell->IsAttached()) return nullptr;
			if (cell->IsExteriorCell()) {
				cell = tes->GetCell(a_point);
				if (!cell || !cell->IsExteriorCell() || !cell->IsAttached()) return nullptr;
			}
			const auto handle = data->CreateReferenceAtLocation(base, a_point, RE::NiPoint3{}, cell,
				a_actor->GetWorldspace(), nullptr, nullptr, RE::ObjectRefHandle(), true, true);  // persistent: outlives the player leaving
			return handle.get().get();
		}

		// Fills the order's marker and destination, and the place for its package.
		bool ResolvePlace(RE::Actor* a_actor, const NpcControl::Where& a_where, float a_radius, Order& a_order,
			PackageFactory::Place& a_place)
		{
			a_place.radius = static_cast<std::uint32_t>(std::clamp(a_radius, 16.0f, 16384.0f));
			RE::TESObjectREFR* ref = nullptr;
			if (a_where.form) {
				a_order.destination = a_where.form;
				auto* form = RE::TESForm::LookupByID(a_where.form);
				if (auto* cell = form ? form->As<RE::TESObjectCELL>() : nullptr) {
					a_place.cell = cell;
					a_order.toCell = true;
					return true;
				}
				ref = ObjectHandle::ResolveRefrByIdOnGameThread(a_where.form);
				if (!ref || ref->IsDeleted() || ref == a_actor) return false;
			} else {
				ref = PlaceMarker(a_actor, a_where.point.value_or(a_actor->GetPosition()));
				if (!ref) return false;
				a_order.destination = ref->GetFormID();
				a_order.marker = Marker{ ref->GetFormID(), ref->GetPosition() };
			}
			a_place.ref = ref->GetHandle();
			return static_cast<bool>(a_place.ref);
		}

		// ------------------------------------------------------------------
		// Putting back what cannot be put back now: retried, and remembered in saves
		// ------------------------------------------------------------------
		float Today()
		{
			const auto* calendar = RE::Calendar::GetSingleton();
			return calendar ? calendar->GetDaysPassed() : 0.0f;
		}

		void UndoLater(Undo a_undo)
		{
			a_undo.since = Today();
			g_pending.push_back(std::move(a_undo));
			g_pendingLive.store(true, std::memory_order_release);
		}

		// Tells apart two NPCs that had the same dynamic id one after the other. 0 for an NPC of a
		// plugin, whose id is its own for ever, and where nothing lasting is known.
		RE::FormID KindOf(RE::Actor* a_actor)
		{
			if (!SaveRules::IsDynamicId(a_actor->GetFormID())) return 0;
			if (const auto* leveled = a_actor->extraList.GetByType<RE::ExtraLeveledCreature>(); leveled && leveled->originalBase &&
				!SaveRules::IsDynamicId(leveled->originalBase->GetFormID())) {
				return leveled->originalBase->GetFormID();
			}
			const auto* base = a_actor->GetActorBase();
			for (int i = 0; base && i < 8; ++i) {
				if (!SaveRules::IsDynamicId(base->GetFormID())) return base->GetFormID();
				base = base->baseTemplateForm ? base->baseTemplateForm->As<RE::TESNPC>() : nullptr;
			}
			return 0;
		}

		void DropMarker(const Order& a_order)
		{
			if (!a_order.marker || DeleteMarker(*a_order.marker)) return;
			Undo later;  // its cell was unloaded
			later.marker = a_order.marker;
			UndoLater(std::move(later));
		}

		void EmitTravelEnd(RE::FormID a_id, const Order& a_order, const std::string& a_owner, const char* a_result)
		{
			const auto*    actor = RE::TESForm::LookupByID<RE::Actor>(a_id);
			const auto     pos = actor ? actor->GetPosition() : a_order.lastPos;
			nlohmann::json payload{ { "actor_id", a_id }, { "result", a_result }, { "arrived", std::string_view(a_result) == "arrived" },
				{ "destination_id", a_order.marker ? 0 : a_order.destination }, { "seconds", a_order.elapsed },
				{ "pos", { { "x", pos.x }, { "y", pos.y }, { "z", pos.z } } }, { "owner", a_owner }, { "blocker_id", a_order.blocker } };
			if (a_order.instead.is_object()) payload["package"] = a_order.instead;
			EventBridge::GetSingleton()->EmitSyntheticEvent("npc_travel_end", "native", std::move(payload));
		}

		// Forgets the order of an actor; the caller has already taken its package out of the hot state.
		void EndOrder(RE::FormID a_id, Cold& a_cold, const std::string& a_owner, const char* a_result)
		{
			if (!a_cold.order) return;
			const Order order = std::move(*a_cold.order);
			a_cold.order.reset();
			PackageFactory::Retire(order.package);
			DropMarker(order);
			if (order.travel && !order.arrived) EmitTravelEnd(a_id, order, a_owner, a_result);
		}

		// True when nothing is left to do.
		bool TryUndo(const Undo& a_undo)
		{
			const auto id = a_undo.marker ? a_undo.marker->id : a_undo.actor;
			auto*      form = RE::TESForm::LookupByID(id);
			const bool known = form != nullptr;
			auto*      actor = form && !a_undo.marker ? form->As<RE::Actor>() : nullptr;
			const bool alive = a_undo.marker ? form && form->As<RE::TESObjectREFR>() : actor && !actor->IsDeleted();
			switch (SaveRules::DecideUndo(id, known, alive, a_undo.kind, actor ? KindOf(actor) : 0, Today() - a_undo.since)) {
			case SaveRules::UndoStep::kWait:
				return false;  // its cell is not loaded
			case SaveRules::UndoStep::kDrop:
				logger::info("[NpcControl] nothing to put back on {:08X}: it is gone", id);
				return true;
			case SaveRules::UndoStep::kApply:
				break;
			}
			if (a_undo.marker) return DeleteMarker(*a_undo.marker);
			if (a_undo.package && actor->IsPlayerRef() && !g_playerDriven.load(std::memory_order_acquire)) RE::PlayerCharacter::GetSingleton()->SetAIDriven(false);
			if (a_undo.movement && IsVerifiedRuntime()) ReleaseMovement(actor);
			if (a_undo.sneak) ClearSneakInputs(actor, false);
			if (a_undo.home) WriteHome(actor, *a_undo.home);
			for (const auto& [av, delta] : a_undo.values) AddPermanent(actor, av, -delta);
			Reevaluate(actor);
			return true;
		}

		// The state of an actor that is about to be changed. What an earlier control of it has left to
		// undo is undone first, or it would later undo the new one.
		Cold& ColdFor(RE::Actor* a_actor)
		{
			const auto id = a_actor->GetFormID();
			std::erase_if(g_pending, [id](const Undo& a_undo) { return !a_undo.marker && a_undo.actor == id && TryUndo(a_undo); });
			auto&      cold = g_cold[id];
			const auto kind = KindOf(a_actor);
			if (cold.kind != 0 && cold.kind != kind) {  // another NPC has got the id
				EditHot(id, [](Hot& h) { h.package = nullptr; h.pin = {}; h.blockUntil = 0; h.deny = 0; h.sneak = false; });
				EndOrder(id, cold, cold.owners.contains(NpcControl::kPackage) ? cold.owners[NpcControl::kPackage] : std::string{}, "lost");
				CancelTurn(id, cold);
				cold = {};
			}
			cold.kind = kind;
			return cold;
		}

		void SetPackage(RE::Actor* a_actor, RE::TESPackage* a_package, std::optional<Order> a_order, const std::string& a_owner)
		{
			const auto a_id = a_actor->GetFormID();
			auto&      cold = ColdFor(a_actor);
			const auto previous = cold.owners.contains(NpcControl::kPackage) ? cold.owners[NpcControl::kPackage] : a_owner;
			EditHot(a_id, [a_package](Hot& h) { h.package = a_package; });
			EndOrder(a_id, cold, previous, "cancelled");
			cold.owners[NpcControl::kPackage] = a_owner;
			if (a_id == kPlayerId) DrivePlayer(true);
			if (a_order && a_order->travel) g_travelling.store(true, std::memory_order_release);
			cold.order = std::move(a_order);
		}

		// The living person right in front of an actor, on the way it looks or the way it goes. 0 = nobody.
		RE::FormID WhoIsInTheWay(RE::Actor* a_actor, RE::FormID a_destination)
		{
			constexpr float kReach = 192.0f, kHeight = 128.0f, kCos = 0.5f;  // 60 degrees to each side
			const auto      me = a_actor->GetPosition();
			const float     face = a_actor->data.angle.z;
			RE::NiPoint3    ways[2]{ { std::sin(face), std::cos(face), 0.0f }, {} };
			if (const auto* to = RE::TESForm::LookupByID<RE::TESObjectREFR>(a_destination)) {
				const auto  d = to->GetPosition() - me;
				const float dist = std::hypot(d.x, d.y);
				if (dist > 1.0f) ways[1] = { d.x / dist, d.y / dist, 0.0f };
			}
			RE::FormID who = 0;
			float      nearest = kReach;
			const auto consider = [&](const RE::Actor* a_other) {
				if (!a_other || a_other == a_actor || a_other->IsDead() || a_other->IsDisabled() || !a_other->Is3DLoaded()) return;
				const auto  d = a_other->GetPosition() - me;
				const float away = std::hypot(d.x, d.y);
				if (std::abs(d.z) > kHeight || away >= nearest) return;
				if (away >= 1.0f && std::ranges::none_of(ways, [&](const auto& w) { return (d.x * w.x + d.y * w.y) / away >= kCos; })) return;
				nearest = away;
				who = a_other->GetFormID();
			};
			if (auto* lists = RE::ProcessLists::GetSingleton()) {
				lists->ForEachHighActor([&](RE::Actor* a_other) {
					consider(a_other);
					return RE::BSContainer::ForEachResult::kContinue;
				});
			}
			consider(RE::PlayerCharacter::GetSingleton());
			return who;
		}

		// The engine says itself that an actor cannot get through, or that something else outranks the
		// order. nullptr while there is hope.
		const char* CheckRunning(RE::Actor* a_actor, Order& a_order, float a_delta, bool a_excused)
		{
			auto* process = a_actor->GetActorRuntimeData().currentProcess;
			if (!process || !a_actor->Is3DLoaded() || a_actor->IsPlayerRef()) return nullptr;
			auto& running = process->middleHigh && process->middleHigh->runOncePackage.package ? process->middleHigh->runOncePackage : process->currentPackage;
			bool  blocked = false;
			bool  foreign = false;
			{
				RE::BSSpinLockGuard lk(running.packageLock);
				const auto*         package = running.package;
				blocked = package && package->packData.packType == RE::PACKAGE_TYPE::kMovementBlocked;
				foreign = package && package != a_order.package && !blocked;
				if (foreign && a_order.foreign + a_delta >= kForeignSeconds) {
					const auto kind = KindOfPackage(package);
					const auto* file = package->GetFile(0);
					a_order.instead = { { "form_id", package->GetFormID() }, { "plugin", file ? std::string(file->GetFilename()) : std::string{} },
						{ "activity", kind.activity }, { "busy", kind.busy } };
				}
			}
			if (blocked) {
				a_order.blocked += a_delta;
				if (a_order.blocked >= kBlockedSeconds) {
					a_order.blocker = WhoIsInTheWay(a_actor, a_order.destination);
					if (!a_order.blocker || a_order.blocked >= kBlockedByPersonSeconds) return "blocked";
				}
			} else {
				a_order.blocked = std::max(0.0f, a_order.blocked - 2.0f * a_delta);
				a_order.blocker = 0;
			}
			if (!foreign || a_excused) {
				a_order.foreign = 0.0f;
				a_order.reminded = false;
				a_order.instead = nullptr;
			} else if ((a_order.foreign += a_delta) >= kForeignSeconds) {
				return "overruled";
			} else if (a_order.foreign >= kForeignRemind && !a_order.reminded) {
				a_order.reminded = true;
				Reevaluate(a_actor);
			}
			return nullptr;
		}

		// Why the journey is over, or nullptr while it goes on.
		const char* CheckTravel(RE::FormID a_id, Order& a_order, float a_delta)
		{
			a_order.elapsed += a_delta;
			auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_id);
			if (actor) {
				const auto pos = actor->GetPosition();
				auto*      cell = actor->GetParentCell();
				if (actor->IsDead() || actor->IsDeleted() || actor->IsDisabled()) return "dead";
				if (a_order.toCell) {
					if (cell && cell->GetFormID() == a_order.destination) return "arrived";
				} else if (a_order.furniture) {
					const auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(a_order.destination);
					if (!ref || ref->IsDeleted() || ref->IsDisabled()) return "lost";
					const auto state = actor->AsActorState()->GetSitSleepState();
					const auto used = actor->GetOccupiedFurniture().get();
					if (used && used.get() == ref && (state == RE::SIT_SLEEP_STATE::kIsSitting || state == RE::SIT_SLEEP_STATE::kIsSleeping)) {
						return "arrived";
					}
				} else {
					const auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(a_order.destination);
					if (!ref || ref->IsDeleted()) return "lost";
					const auto* there = ref->GetParentCell();
					const bool  sameSpace = cell && there && (cell == there || (cell->IsExteriorCell() && there->IsExteriorCell() &&
																				   actor->GetWorldspace() == ref->GetWorldspace()));
					const auto  to = ref->GetPosition() - pos;
					if (sameSpace && std::hypot(to.x, to.y) <= std::max(a_order.options.radius, 16.0f) + 64.0f && std::abs(to.z) <= 256.0f) {
						return "arrived";
					}
				}
				const bool fighting = actor->IsInCombat();
				if (fighting && a_order.options.stopOnCombat) return "combat";
				const auto* topics = RE::MenuTopicManager::GetSingleton();
				const bool  talking = topics && topics->speaker.get().get() == actor;
				if (const auto* why = CheckRunning(actor, a_order, a_delta, fighting || talking)) return why;
				if (fighting || talking || !actor->Is3DLoaded() || pos.GetDistance(a_order.lastPos) > kStuckDistance) {
					a_order.lastPos = pos;
					a_order.still = 0.0f;
				} else if ((a_order.still += a_delta) >= kStuckSeconds) {
					return "stuck";
				}
			}
			return a_order.options.timeout > 0.0f && a_order.elapsed >= a_order.options.timeout ? "timeout" : nullptr;
		}

		// Puts back the given facets of one actor. a_owner limits it to what that owner holds.
		void ReleaseActor(RE::FormID a_id, std::uint32_t a_facets, const std::string* a_owner)
		{
			const auto it = g_cold.find(a_id);
			if (it == g_cold.end()) return;
			auto& cold = it->second;
			auto* actor = Orderable(a_id);
			if (actor && cold.kind != 0 && cold.kind != KindOf(actor)) actor = nullptr;  // another NPC has got the id
			bool reevaluate = false;
			Undo later{ .actor = a_id, .kind = cold.kind };

			const auto take = [&](std::uint32_t a_facet) {
				if ((a_facets & a_facet) == 0) return false;
				const auto o = cold.owners.find(a_facet);
				if (o == cold.owners.end() || (a_owner && o->second != *a_owner)) return false;
				cold.owners.erase(o);
				return true;
			};

			const auto packageOwner = cold.owners.contains(NpcControl::kPackage) ? cold.owners[NpcControl::kPackage] : std::string{};
			if (take(NpcControl::kPackage)) {
				EditHot(a_id, [](Hot& h) { h.package = nullptr; });
				EndOrder(a_id, cold, packageOwner, "cancelled");
				if (a_id == kPlayerId) DrivePlayer(false);
				reevaluate = true;
				later.package = true;
			}
			if (take(NpcControl::kTarget)) EditHot(a_id, [](Hot& h) { h.pin = {}; });
			if (take(NpcControl::kCombat)) EditHot(a_id, [](Hot& h) { h.blockUntil = 0; });
			if (take(NpcControl::kActions)) EditHot(a_id, [](Hot& h) { h.deny = 0; });
			if (take(NpcControl::kSneak)) {
				EditHot(a_id, [](Hot& h) { h.sneak = false; });
				if (actor) ClearSneakInputs(actor, cold.sneakWas);
				later.sneak = !cold.sneakWas;
			}
			if (take(NpcControl::kMovement)) {
				CancelTurn(a_id, cold);
				if (actor) ReleaseMovement(actor);
				later.movement = true;
			}
			if (take(NpcControl::kHome)) {
				if (actor && cold.home) WriteHome(actor, *cold.home);
				later.home = cold.home;
				cold.home.reset();
				reevaluate = true;
			}
			if (a_facets & NpcControl::kValues) {
				for (auto v = cold.values.begin(); v != cold.values.end();) {
					if (a_owner && v->second.owner != *a_owner) {
						++v;
						continue;
					}
					if (actor) AddPermanent(actor, v->first, -v->second.delta);
					later.values[v->first] = v->second.delta;
					v = cold.values.erase(v);
				}
			}
			if (cold.owners.empty() && cold.values.empty()) g_cold.erase(it);
			if (reevaluate) Reevaluate(actor);
			// Not in memory now, but its cell keeps the changes.
			if (!actor && !later.Empty() && !RE::TESForm::LookupByID(a_id)) UndoLater(std::move(later));
		}

		// Watches every journey; ends those that are over.
		void WatchTravel()
		{
			const auto now = NowMs();
			const auto delta = std::min(static_cast<float>(now - g_lastWatch) / 1000.0f, 1.0f);
			g_lastWatch = now;
			std::vector<std::pair<RE::FormID, const char*>> over;
			bool                                            any = false;
			for (auto& [id, cold] : g_cold) {
				if (!cold.order || !cold.order->travel || cold.order->arrived) continue;
				any = true;
				if (const auto* result = CheckTravel(id, *cold.order, delta)) over.emplace_back(id, result);
			}
			g_travelling.store(any, std::memory_order_release);
			for (const auto& [id, result] : over) {
				auto&      cold = g_cold[id];
				const auto owner = cold.owners[NpcControl::kPackage];
				if (cold.order->options.stay && std::string_view(result) == "arrived") {
					EmitTravelEnd(id, *cold.order, owner, result);
					cold.order->arrived = true;
					continue;
				}
				EndOrder(id, cold, owner, result);
				ReleaseActor(id, NpcControl::kPackage, nullptr);
			}
		}

		// "Go" beats an earlier "stand still", whoever gave it: the engine lets the hold win silently.
		void SetOrder(RE::Actor* a_actor, Order a_order, const std::string& a_owner)
		{
			const auto id = a_actor->GetFormID();
			ReleaseActor(id, NpcControl::kMovement, nullptr);
			SetPackage(a_actor, a_order.package, a_order, a_owner);
			Reevaluate(a_actor);
		}

		void StandStill(RE::Actor* a_actor)
		{
			NativeKeepOffset(a_actor, a_actor->GetHandle(), RE::NiPoint3{}, 20.0f, 10.0f);
			NativeSetDontMove(a_actor, true);
		}

		// Keeping an offset of an angle from itself makes an actor turn. Fed the angle that is left,
		// it slows down by itself near the end.
		void WatchTurns()
		{
			bool any = false;
			for (auto& [id, cold] : g_cold) {
				if (!cold.turn) continue;
				const char* result = nullptr;
				float       left = 0.0f;
				auto*       actor = ControllableNpc(id);
				auto        x = cold.turn->x;
				auto        y = cold.turn->y;
				if (cold.turn->target) {
					if (const auto* target = RE::TESForm::LookupByID<RE::TESObjectREFR>(cold.turn->target); target && !target->IsDeleted()) {
						x = target->GetPositionX();
						y = target->GetPositionY();
					} else {
						result = "lost";
					}
				}
				if (!actor || actor->IsDead() || !actor->Is3DLoaded()) result = "lost";
				if (!result) {
					left = std::remainder(std::atan2(x - actor->GetPositionX(), y - actor->GetPositionY()) - actor->data.angle.z, 2.0f * std::numbers::pi_v<float>);
					if (std::abs(left) <= kTurnedEnough) {
						result = "done";
					} else if (NowMs() >= cold.turn->until) {
						result = "timeout";
					}
				}
				if (!result) {
					any = true;
					// Straight behind, "left" and "right" are equally near and the sign flips from frame to
					// frame: keep the side chosen first, or the actor stands there undecided.
					constexpr float kBehind = 2.5f;
					if (std::abs(left) < kBehind || cold.turn->side == 0.0f) cold.turn->side = left < 0.0f ? -1.0f : 1.0f;
					NativeKeepOffset(actor, actor->GetHandle(), RE::NiPoint3{}, 20.0f, 10.0f,
						cold.turn->side * std::min(std::abs(left), kBehind));
					continue;
				}
				cold.turn.reset();
				if (actor && !actor->IsDead() && actor->Is3DLoaded()) StandStill(actor);
				EmitTurnEnd(id, result, left, cold.owners[NpcControl::kMovement]);
			}
			g_turning.store(any, std::memory_order_release);
		}

		// The world is going away: keep the packages for reuse, touch nothing in it.
		void AbandonOrders()
		{
			for (auto& [id, cold] : g_cold) {
				if (cold.order) PackageFactory::Retire(cold.order->package);
			}
			g_travelling.store(false, std::memory_order_release);
			g_turning.store(false, std::memory_order_release);
			PackageFactory::ForgetSwaps();
		}

		nlohmann::json HomeToJson(const Home& a_home)
		{
			return { { "form", a_home.form }, { "x", a_home.pos.x }, { "y", a_home.pos.y }, { "z", a_home.pos.z }, { "rot", a_home.rot } };
		}

		bool Post(const char* a_tag, std::function<void()> a_fn)
		{
			return GameThreadDispatcher::GetSingleton()->PostMutation(a_tag, [fn = std::move(a_fn)]() {
				std::scoped_lock lk(g_coldLock);
				fn();
			});
		}

		void Refused(const char* a_what, RE::FormID a_id)
		{
			logger::warn("[NpcControl] {}: actor {:08X} or its argument is not usable", a_what, a_id);
		}
	}

	NpcControl* NpcControl::GetSingleton()
	{
		static NpcControl singleton;
		return &singleton;
	}

	void NpcControl::Install()
	{
		if (supported_.load(std::memory_order_acquire) != 0) return;
		std::uint32_t mask = kPackages | kVoice | kHome | kValues;
		if (REL::Module::IsVR()) {
			logger::warn("[NpcControl] Skyrim VR: hook-based NPC control is off");
			supported_.store(mask, std::memory_order_release);
			return;
		}

		REL::Relocation<std::uintptr_t> charVt{ RE::Character::VTABLE[0] };
		if (VtableNames(charVt.address(), "AVCharacter@@")) {
			// Read the original into place before the slot is live: job threads may already run.
			const auto* slots = reinterpret_cast<const std::uintptr_t*>(charVt.address());
			AliasPackageHook<0>::func = slots[0x49];
			charVt.write_vfunc(0x49, AliasPackageHook<0>::thunk);
			REL::Relocation<std::uintptr_t> playerVt{ RE::PlayerCharacter::VTABLE[0] };
			if (VtableNames(playerVt.address(), "AVPlayerCharacter@@")) {
				AliasPackageHook<1>::func = reinterpret_cast<const std::uintptr_t*>(playerVt.address())[0x49];
				playerVt.write_vfunc(0x49, AliasPackageHook<1>::thunk);
				g_playerOrders = true;
			}
			UpdateHook::func = slots[0xAD];
			charVt.write_vfunc(0xAD, UpdateHook::thunk);
			if (!REL::Module::IsVR()) {
				KillHook::func = slots[0x10E];
				charVt.write_vfunc(0x10E, KillHook::thunk);
			}
			mask |= kPackage | kSneak;

			REL::Relocation<std::uintptr_t> packageVt{ RE::VTABLE_TESPackage[0] };
			if (VtableNames(packageVt.address(), "AVTESPackage@@")) {
				DeletePackageHook::func = reinterpret_cast<const std::uintptr_t*>(packageVt.address())[0];
				packageVt.write_vfunc(0, DeletePackageHook::thunk);
			}
		}

		if (IsVerifiedRuntime()) {
			mask |= kMovement;

			// StartCombat: mov dl,1 / mov rcx,rdi / call [rax+4C8h]
			constexpr std::array<std::uint8_t, 11> kSelfCheck{ 0xB2, 0x01, 0x48, 0x8B, 0xCF, 0xFF, 0x90, 0xC8, 0x04, 0x00, 0x00 };
			const auto startCombat = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(37608, 38561) }.address();
			const auto site = startCombat + (REL::Module::IsAE() ? 0x8F : 0x8D);
			if ((mask & kPackage) && std::memcmp(reinterpret_cast<const void*>(site), kSelfCheck.data(), kSelfCheck.size()) == 0) {
				g_selfCheckReturn = site + kSelfCheck.size();
				IsDeadHook::func = reinterpret_cast<const std::uintptr_t*>(charVt.address())[0x99];
				charVt.write_vfunc(0x99, IsDeadHook::thunk);
				mask |= kCombat;
			}

			REL::Relocation<std::uintptr_t> stdVt{ RE::VTABLE_CombatTargetSelectorStandard[0] };
			REL::Relocation<std::uintptr_t> fixedVt{ RE::VTABLE_CombatTargetSelectorFixed[0] };
			if (VtableNames(stdVt.address(), "AVCombatTargetSelectorStandard@@") &&
				VtableNames(fixedVt.address(), "AVCombatTargetSelectorFixed@@")) {
				SelectTargetHook<0>::func = reinterpret_cast<const std::uintptr_t*>(stdVt.address())[6];
				stdVt.write_vfunc(6, SelectTargetHook<0>::thunk);
				SelectTargetHook<1>::func = reinterpret_cast<const std::uintptr_t*>(fixedVt.address())[6];
				fixedVt.write_vfunc(6, SelectTargetHook<1>::thunk);
				mask |= kTarget;
			}

			if (InstallActionDeny()) mask |= kActions;
		}

		supported_.store(mask, std::memory_order_release);
		if (mask == kAll) {
			logger::info("[NpcControl] all features available");
		} else {
			const auto msg = std::format("some features are off on game version {} (available mask 0x{:X})",
				REL::Module::get().version().string("."), mask);
			logger::warn("[NpcControl] {}", msg);
			Core::Diagnostics::GetSingleton()->Record("warn", "NpcControl", msg);
		}
	}

	// ----------------------------------------------------------------------
	// Queries
	// ----------------------------------------------------------------------
	std::optional<NpcControl::AiState> NpcControl::GetAiState(RE::FormID a_actorId)
	{
		if (a_actorId == 0) return std::nullopt;
		auto res = GameThreadDispatcher::GetSingleton()->RunSyncQuery<AiState>("GetNpcAiState", [a_actorId]() {
			AiState out;
			auto*   actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
			if (!actor || actor->IsDeleted()) return out;
			out.valid = true;
			auto& rt = actor->GetActorRuntimeData();
			if (auto* pkg = actor->GetCurrentPackage()) {
				out.package = GameApi::BuildFormSnapshot(pkg);
				out.packageType = static_cast<std::int32_t>(pkg->packData.packType.underlying());
				out.fleeing = pkg->packData.packType == RE::PACKAGE_TYPE::kFlee || pkg->packData.packType == RE::PACKAGE_TYPE::kFleeNotCombat;
				const auto kind = KindOfPackage(pkg);
				out.activity = kind.activity;
				out.busy = kind.busy;
				if (rt.currentProcess) out.procedureIndex = rt.currentProcess->currentPackage.currentProcedureIndex;
			}
			if (const auto* scene = actor->GetCurrentScene()) out.scene = scene->GetFormID();
			out.sneaking = actor->IsSneaking();
			out.inCombat = actor->IsInCombat();
			if (const auto target = rt.currentCombatTarget.get()) out.combatTarget = target->GetFormID();
			if (auto* cc = rt.combatController) {
				out.fleeing = out.fleeing || (cc->state && cc->state->isFleeing);
				if (auto* group = cc->combatGroup) {
					std::vector<RE::ActorHandle> handles;
					{
						RE::BSReadLockGuard guard(group->lock);
						for (const auto& t : group->targets) handles.push_back(t.targetHandle);
					}
					for (const auto& h : handles) {
						if (const auto t = h.get()) out.combatTargets.push_back(t->GetFormID());
					}
				}
			}
			std::scoped_lock lk(g_coldLock);
			if (const auto it = g_cold.find(a_actorId); it != g_cold.end()) {
				for (const auto& [facet, owner] : it->second.owners) out.controls |= facet;
				Hot hot;
				if (!ReadHot(actor, hot) || hot.blockUntil <= NowMs()) out.controls &= ~static_cast<std::uint32_t>(kCombat);
				if (!it->second.values.empty()) out.controls |= kValues;
			}
			if (const auto* base = actor->GetActorBase()) {
				if (g_basePackages.contains(base->GetFormID())) out.controls |= kPackages;
				if (g_baseVoices.contains(base->GetFormID())) out.controls |= kVoice;
			}
			return out;
		});
		if (!res || !res->valid) return std::nullopt;
		return res;
	}

	std::optional<std::vector<FormSnapshot>> NpcControl::GetPackages(RE::FormID a_actorId)
	{
		if (a_actorId == 0) return std::nullopt;
		using Result = std::optional<std::vector<FormSnapshot>>;
		auto res = GameThreadDispatcher::GetSingleton()->RunSyncQuery<Result>("GetNpcPackages", [a_actorId]() -> Result {
			auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
			auto* base = actor ? actor->GetActorBase() : nullptr;
			if (!base) return std::nullopt;
			std::vector<FormSnapshot> out;
			for (const auto* pkg : ReadPackages(base)) out.push_back(GameApi::BuildFormSnapshot(pkg));
			return out;
		});
		return res ? *res : std::nullopt;
	}

	// ----------------------------------------------------------------------
	// Setters
	// ----------------------------------------------------------------------
	bool NpcControl::OverridePackage(RE::FormID a_actorId, RE::FormID a_packageId, std::string a_owner)
	{
		if (!a_actorId || !a_packageId || !(SupportedFacets() & kPackage)) return false;
		return Post("NpcOverridePackage", [=]() {
			auto* actor = Orderable(a_actorId);
			auto* pkg = RE::TESForm::LookupByID<RE::TESPackage>(a_packageId);
			if (!actor || !pkg) return Refused("override_package", a_actorId);
			SetPackage(actor, pkg, std::nullopt, a_owner);
			Reevaluate(actor);
		});
	}

	bool NpcControl::Travel(RE::FormID a_actorId, Where a_where, TravelOptions a_options, std::string a_owner)
	{
		if (!a_actorId || a_where.form == a_actorId || !std::isfinite(a_options.radius) || !std::isfinite(a_options.timeout) ||
			(!a_where.form && !a_where.point) || !(SupportedFacets() & kPackage)) {
			return false;
		}
		return Post("NpcTravel", [=]() {
			auto*                 actor = Orderable(a_actorId);
			Order                 order;
			PackageFactory::Place place;
			if (!actor || actor->IsDead() || actor->IsDisabled() || !ResolvePlace(actor, a_where, a_options.radius, order, place)) {
				EmitTravelEnd(a_actorId, order, a_owner, "refused");
				return Refused("travel_to", a_actorId);
			}
			order.travel = true;
			order.options = a_options;
			order.lastPos = actor->GetPosition();
			order.package = PackageFactory::MakeTravel(a_actorId, place, a_options.speed);
			if (!order.package) {
				DropMarker(order);
				return EmitTravelEnd(a_actorId, order, a_owner, "refused");
			}
			SetOrder(actor, std::move(order), a_owner);
		});
	}

	bool NpcControl::UseFurniture(RE::FormID a_actorId, RE::FormID a_furnitureId, TravelOptions a_options, std::string a_owner)
	{
		if (!a_actorId || !a_furnitureId || !std::isfinite(a_options.timeout) || !(SupportedFacets() & kPackage)) return false;
		return Post("NpcUseFurniture", [=]() {
			auto* actor = Orderable(a_actorId);
			auto* ref = ObjectHandle::ResolveRefrByIdOnGameThread(a_furnitureId);
			auto* base = ref ? ref->GetBaseObject() : nullptr;
			Order order;
			order.destination = a_furnitureId;
			if (!actor || actor->IsDead() || actor->IsDisabled() || !base || !base->Is(RE::FormType::Furniture) ||
				ref->IsDeleted() || ref->IsDisabled()) {
				EmitTravelEnd(a_actorId, order, a_owner, "refused");
				return Refused("use_furniture", a_actorId);
			}
			order.travel = true;
			order.furniture = true;
			order.options = a_options;
			order.options.stay = true;
			order.lastPos = actor->GetPosition();
			order.package = PackageFactory::MakeUse(a_actorId, ref->GetHandle());
			if (!order.package) return EmitTravelEnd(a_actorId, order, a_owner, "refused");
			SetOrder(actor, std::move(order), a_owner);
		});
	}

	bool NpcControl::Follow(RE::FormID a_actorId, RE::FormID a_targetId, float a_min, float a_max, std::string a_owner)
	{
		if (!a_actorId || !a_targetId || a_actorId == a_targetId || !std::isfinite(a_min) || !std::isfinite(a_max) ||
			!(SupportedFacets() & kPackage)) {
			return false;
		}
		return Post("NpcFollow", [=]() {
			auto* actor = Orderable(a_actorId);
			auto* target = ObjectHandle::ResolveActorByIdOnGameThread(a_targetId);
			if (!actor || !target || actor->IsDead() || actor->IsDisabled() || target->IsDeleted()) {
				return Refused("follow_actor", a_actorId);
			}
			const auto min = std::max(a_min, 32.0f);
			Order      order;
			order.package = PackageFactory::MakeFollow(a_actorId, target->GetHandle(), min, std::max(a_max, min + 32.0f));
			if (!order.package) return;
			SetOrder(actor, std::move(order), a_owner);
		});
	}

	bool NpcControl::UseMagic(RE::FormID a_actorId, RE::FormID a_spellId, RE::FormID a_targetId, float a_seconds, std::string a_owner)
	{
		if (!a_actorId || !a_spellId || !std::isfinite(a_seconds) || !(SupportedFacets() & kPackage)) return false;
		return Post("NpcUseMagic", [=]() {
			auto* actor = Orderable(a_actorId);
			auto* spell = RE::TESForm::LookupByID<RE::SpellItem>(a_spellId);
			auto* shout = RE::TESForm::LookupByID<RE::TESShout>(a_spellId);
			auto* target = a_targetId ? ObjectHandle::ResolveRefrByIdOnGameThread(a_targetId) : actor;
			if (!actor || actor->IsDead() || actor->IsDisabled() || (!spell && !shout) || (spell && spell->IsPermanent()) || !target ||
				target->IsDeleted() || target->IsDisabled()) {
				return Refused("use_magic", a_actorId);
			}
			Order order;
			const auto handle = target == actor ? RE::ObjectRefHandle{} : target->GetHandle();
			order.package = spell ? PackageFactory::MakeMagic(a_actorId, spell, handle, std::clamp(a_seconds, 0.0f, 600.0f)) :
									PackageFactory::MakeShout(a_actorId, shout, handle);
			if (!order.package) return;
			SetOrder(actor, std::move(order), a_owner);
		});
	}

	bool NpcControl::UseWeapon(RE::FormID a_actorId, RE::FormID a_targetId, bool a_ranged, bool a_damage, float a_pause, std::string a_owner)
	{
		if (!a_actorId || !a_targetId || a_actorId == a_targetId || !std::isfinite(a_pause) || !(SupportedFacets() & kPackage)) return false;
		return Post("NpcUseWeapon", [=]() {
			auto* actor = Orderable(a_actorId);
			auto* target = ObjectHandle::ResolveRefrByIdOnGameThread(a_targetId);
			if (!actor || actor->IsDead() || actor->IsDisabled() || !target || target->IsDeleted() || target->IsDisabled()) {
				return Refused("use_weapon", a_actorId);
			}
			Order order;
			order.package = PackageFactory::MakeWeapon(a_actorId, target->GetHandle(), a_ranged, a_damage, std::clamp(a_pause, 0.0f, 600.0f));
			if (!order.package) return;
			SetOrder(actor, std::move(order), a_owner);
		});
	}

	bool NpcControl::Wander(RE::FormID a_actorId, Where a_where, float a_radius, std::string a_owner)
	{
		if (!a_actorId || a_where.form == a_actorId || !std::isfinite(a_radius) || !(SupportedFacets() & kPackage)) return false;
		return Post("NpcWander", [=]() {
			auto*                 actor = Orderable(a_actorId);
			Order                 order;
			PackageFactory::Place place;
			if (!actor || actor->IsDead() || actor->IsDisabled() || !ResolvePlace(actor, a_where, a_radius, order, place)) {
				return Refused("wander", a_actorId);
			}
			order.package = PackageFactory::MakeSandbox(a_actorId, place);
			if (!order.package) return DropMarker(order);
			SetOrder(actor, std::move(order), a_owner);
		});
	}

	bool NpcControl::EditPackages(RE::FormID a_actorId, std::uint32_t a_mode, std::vector<RE::FormID> a_packages,
		std::int32_t a_index, std::string a_owner)
	{
		if (!a_actorId || a_mode > static_cast<std::uint32_t>(ListEdit::kRemove)) return false;
		return Post("NpcEditPackages", [=]() {
			auto* actor = ControllableNpc(a_actorId);
			auto* base = actor ? actor->GetActorBase() : nullptr;
			if (!base) return Refused("edit packages", a_actorId);
			std::vector<RE::TESPackage*> given;
			for (const auto id : a_packages) {
				auto* pkg = RE::TESForm::LookupByID<RE::TESPackage>(id);
				if (!pkg) {
					logger::warn("[NpcControl] {:08X} is not a package; list of {:08X} left unchanged", id, a_actorId);
					return;
				}
				given.push_back(pkg);
			}

			auto       list = ReadPackages(base);
			const auto original = list;
			const auto dropGiven = [&] {
				std::erase_if(list, [&](auto* p) { return std::ranges::find(given, p) != given.end(); });
			};
			switch (static_cast<ListEdit>(a_mode)) {
			case ListEdit::kReplace:
				list = given;
				break;
			case ListEdit::kInsert:
				{
					dropGiven();  // inserting a package already in the list moves it
					const auto size = static_cast<std::int32_t>(list.size());
					const auto at = a_index < 0 ? size : std::min(a_index, size);
					list.insert(list.begin() + at, given.begin(), given.end());
					break;
				}
			case ListEdit::kRemove:
				dropGiven();
				break;
			}

			auto [it, fresh] = g_basePackages.try_emplace(base->GetFormID());
			if (fresh) it->second.original = original;
			it->second.owner = a_owner;
			WritePackages(base, list);
			ReevaluateBase(base);
		});
	}

	bool NpcControl::HoldPosition(RE::FormID a_actorId, std::string a_owner)
	{
		if (!a_actorId || !(SupportedFacets() & kMovement)) return false;
		return Post("NpcHoldPosition", [=]() {
			auto* actor = ControllableNpc(a_actorId);
			if (!actor || actor->IsDead() || !actor->Is3DLoaded()) return Refused("hold_position", a_actorId);
			auto& cold = ColdFor(actor);
			CancelTurn(a_actorId, cold);
			cold.owners[kMovement] = a_owner;
			StandStill(actor);
		});
	}

	bool NpcControl::TurnTo(RE::FormID a_actorId, RE::FormID a_targetId, float a_x, float a_y, std::string a_owner)
	{
		if (!a_actorId || a_actorId == a_targetId || !std::isfinite(a_x) || !std::isfinite(a_y) || !(SupportedFacets() & kMovement)) return false;
		return Post("NpcTurnTo", [=]() {
			auto* actor = ControllableNpc(a_actorId);
			// Seated, lying or kneeling actors cannot turn.
			if (!actor || actor->IsDead() || !actor->Is3DLoaded() || actor->AsActorState()->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal) {
				EmitTurnEnd(a_actorId, "refused", 0.0f, a_owner);
				return Refused("turn_to", a_actorId);
			}
			auto& cold = ColdFor(actor);
			if (cold.owners.contains(kMovement)) NativeSetDontMove(actor, false);  // was holding
			cold.owners[kMovement] = a_owner;
			CancelTurn(a_actorId, cold);
			cold.turn = Turn{ a_targetId, a_x, a_y, NowMs() + kTurnTimeoutMs, a_owner };
			g_turning.store(true, std::memory_order_release);
		});
	}

	bool NpcControl::FollowWithOffset(RE::FormID a_actorId, RE::FormID a_targetId, float a_x, float a_y, float a_z,
		float a_catchUpRadius, float a_followRadius, std::string a_owner)
	{
		if (!a_actorId || !a_targetId || a_actorId == a_targetId || !(SupportedFacets() & kMovement) ||
			!std::isfinite(a_x) || !std::isfinite(a_y) || !std::isfinite(a_z) ||
			!std::isfinite(a_catchUpRadius) || !std::isfinite(a_followRadius)) {
			return false;
		}
		return Post("NpcFollowWithOffset", [=]() {
			auto* actor = ControllableNpc(a_actorId);
			auto* target = ObjectHandle::ResolveActorByIdOnGameThread(a_targetId);
			if (!actor || !target || actor->IsDead() || !actor->Is3DLoaded() || target->IsDeleted()) {
				return Refused("follow_with_offset", a_actorId);
			}
			auto& cold = ColdFor(actor);
			auto& owners = cold.owners;
			CancelTurn(a_actorId, cold);
			if (owners.contains(kMovement)) NativeSetDontMove(actor, false);  // was holding
			owners[kMovement] = a_owner;
			NativeKeepOffset(actor, target->GetHandle(), RE::NiPoint3{ a_x, a_y, a_z },
				std::max(a_catchUpRadius, 1.0f), std::max(a_followRadius, 1.0f));
		});
	}

	bool NpcControl::PinCombatTarget(RE::FormID a_actorId, RE::FormID a_targetId, std::string a_owner)
	{
		if (!a_actorId || !a_targetId || a_actorId == a_targetId || !(SupportedFacets() & kTarget)) return false;
		return Post("NpcPinCombatTarget", [=]() {
			auto* actor = ControllableNpc(a_actorId);
			auto* target = ObjectHandle::ResolveActorByIdOnGameThread(a_targetId);
			if (!actor || !target || actor->IsDead() || actor->IsDisabled() || target->IsDeleted() ||
				target->IsDead() || target->IsDisabled() || !actor->GetActorRuntimeData().currentProcess ||
				!target->GetActorRuntimeData().currentProcess) {
				return Refused("pin_combat_target", a_actorId);
			}
			const RE::ActorHandle handle = target->GetHandle();
			ColdFor(actor).owners[kTarget] = a_owner;
			EditHot(a_actorId, [&](Hot& h) { h.pin = handle; });
			// The selector only chooses among the group's targets, so make it one first.
			auto* cc = actor->GetActorRuntimeData().combatController;
			if (!cc || !GroupHasTarget(cc->combatGroup, handle, true)) actor->StartCombat(target);
		});
	}

	bool NpcControl::BlockCombat(RE::FormID a_actorId, float a_seconds, bool a_stopCurrent, std::string a_owner)
	{
		if (!a_actorId || !std::isfinite(a_seconds) || a_seconds <= 0.0f || !(SupportedFacets() & kCombat)) return false;
		const auto ms = static_cast<std::uint64_t>(std::min(a_seconds, 86400.0f) * 1000.0f);
		return Post("NpcBlockCombat", [=]() {
			auto* actor = ControllableNpc(a_actorId);
			if (!actor) return Refused("block_combat", a_actorId);
			ColdFor(actor).owners[kCombat] = a_owner;
			EditHot(a_actorId, [&](Hot& h) { h.blockUntil = NowMs() + ms; });
			if (a_stopCurrent && !actor->IsDead()) {
				if (auto* cc = actor->GetActorRuntimeData().combatController) cc->stoppedCombat = true;
				actor->StopCombat();
				actor->StopAlarmOnActor();
			}
		});
	}

	bool NpcControl::DenyCombatActions(RE::FormID a_actorId, std::uint32_t a_mask, std::string a_owner)
	{
		if (!a_actorId || !a_mask || (a_mask & ~static_cast<std::uint32_t>(kAllActions)) || !(SupportedFacets() & kActions)) {
			return false;
		}
		return Post("NpcDenyCombatActions", [=]() {
			auto* actor = ControllableNpc(a_actorId);
			if (!actor) return Refused("deny_combat_actions", a_actorId);
			ColdFor(actor).owners[kActions] = a_owner;
			EditHot(a_actorId, [=](Hot& h) { h.deny = a_mask; });
		});
	}

	bool NpcControl::ForceSneak(RE::FormID a_actorId, std::string a_owner)
	{
		if (!a_actorId || !(SupportedFacets() & kSneak)) return false;
		return Post("NpcForceSneak", [=]() {
			auto* actor = ControllableNpc(a_actorId);
			if (!actor || actor->IsDead()) return Refused("force_sneak", a_actorId);
			auto& cold = ColdFor(actor);
			if (!cold.owners.contains(kSneak)) {
				cold.sneakWas = (ActorState2Bits(actor).load() & kForceSneakBit) != 0;
			}
			cold.owners[kSneak] = a_owner;
			EditHot(a_actorId, [](Hot& h) { h.sneak = true; });
		});
	}

	bool NpcControl::SetVoiceType(RE::FormID a_actorId, RE::FormID a_voiceTypeId, std::string a_owner)
	{
		if (!a_actorId || !a_voiceTypeId) return false;
		return Post("NpcSetVoiceType", [=]() {
			auto* actor = ControllableNpc(a_actorId);
			auto* base = actor ? actor->GetActorBase() : nullptr;
			auto* voice = RE::TESForm::LookupByID<RE::BGSVoiceType>(a_voiceTypeId);
			if (!base || !voice) return Refused("set_voice_type", a_actorId);
			auto [it, fresh] = g_baseVoices.try_emplace(base->GetFormID());
			if (fresh) it->second.original = base->voiceType;
			it->second.owner = a_owner;
			base->voiceType = voice;
		});
	}

	bool NpcControl::SetHome(RE::FormID a_actorId, RE::FormID a_refId, std::string a_owner)
	{
		if (!a_actorId || !a_refId) return false;
		return Post("NpcSetHome", [=]() {
			auto* actor = ControllableNpc(a_actorId);
			auto* ref = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
			auto* cell = ref ? ref->GetParentCell() : nullptr;
			if (!actor || !cell) return Refused("set_npc_home", a_actorId);
			RE::TESForm* place = cell;
			if (!cell->IsInteriorCell()) place = ref->GetWorldspace();
			if (!place) return Refused("set_npc_home", a_actorId);

			auto& cold = ColdFor(actor);
			if (!cold.home) {
				const auto& rt = actor->GetActorRuntimeData();
				cold.home = Home{ rt.editorLocForm ? rt.editorLocForm->GetFormID() : 0, rt.editorLocCoord, rt.editorLocRot };
			}
			cold.owners[kHome] = a_owner;
			WriteHome(actor, Home{ place->GetFormID(), ref->GetPosition(), ref->GetAngleZ() });
			Reevaluate(actor);
		});
	}

	bool NpcControl::OverrideActorValue(RE::FormID a_actorId, std::string a_avName, float a_value, std::string a_owner)
	{
		const auto av = GameApi::ParseActorValueName(a_avName);
		if (!a_actorId || !av || !std::isfinite(a_value)) return false;
		const auto key = static_cast<std::uint32_t>(*av);
		return Post("NpcOverrideActorValue", [=]() {
			auto* actor = ControllableNpc(a_actorId);
			if (!actor) return Refused("override_actor_values", a_actorId);
			auto&       value = ColdFor(actor).values[key];  // first: it may still have to undo something
			const float delta = a_value - actor->AsActorValueOwner()->GetActorValue(static_cast<RE::ActorValue>(key));
			value.delta += delta;
			value.owner = a_owner;
			AddPermanent(actor, key, delta);
		});
	}

	bool NpcControl::Release(RE::FormID a_actorId, std::uint32_t a_facets, std::string a_owner, bool a_force)
	{
		if (!a_actorId || !(a_facets & kAll)) return false;
		return Post("NpcRelease", [=]() {
			ReleaseActor(a_actorId, a_facets, a_force ? nullptr : &a_owner);
			if (!(a_facets & (kPackages | kVoice))) return;
			auto* actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
			auto* base = actor ? actor->GetActorBase() : nullptr;
			if (!base) return;
			const auto ours = [&](const auto& a_entries) {
				const auto it = a_entries.find(base->GetFormID());
				return it != a_entries.end() && (a_force || it->second.owner == a_owner);
			};
			if ((a_facets & kPackages) && ours(g_basePackages)) RestoreBasePackages(base->GetFormID(), true);
			if ((a_facets & kVoice) && ours(g_baseVoices)) RestoreBaseVoice(base->GetFormID());
		});
	}

	bool NpcControl::ReleaseOwner(std::string a_owner)
	{
		if (a_owner.empty()) return false;
		return Post("NpcReleaseOwner", [=]() {
			std::vector<RE::FormID> ids;
			for (const auto& [id, cold] : g_cold) ids.push_back(id);
			for (const auto id : ids) ReleaseActor(id, kAll, &a_owner);
			ids.clear();
			for (const auto& [id, entry] : g_basePackages) {
				if (entry.owner == a_owner) ids.push_back(id);
			}
			for (const auto id : ids) RestoreBasePackages(id, true);
			ids.clear();
			for (const auto& [id, entry] : g_baseVoices) {
				if (entry.owner == a_owner) ids.push_back(id);
			}
			for (const auto id : ids) RestoreBaseVoice(id);
		});
	}

	// ----------------------------------------------------------------------
	// Session and saves
	// ----------------------------------------------------------------------
	void NpcControl::OnSaving() { PackageFactory::BeforeSave(); }

	void NpcControl::OnFrame()
	{
		if (PackageFactory::HasSwaps()) {
			static std::atomic<std::uint64_t> nextRestore{ 0 };
			const auto                        now = NowMs();
			auto                              due = nextRestore.load(std::memory_order_relaxed);
			if (now >= due && nextRestore.compare_exchange_strong(due, now + 250)) {
				Post("NpcAfterSave", []() { PackageFactory::AfterSave(); });
			}
		}
		if (g_travelling.load(std::memory_order_acquire) && !EventBridge::GetSingleton()->IsGamePaused()) {
			static std::atomic<std::uint64_t> nextWatch{ 0 };
			const auto                        now = NowMs();
			auto                              due = nextWatch.load(std::memory_order_relaxed);
			if (now >= due && nextWatch.compare_exchange_strong(due, now + 250)) Post("NpcWatchTravel", WatchTravel);
		}
		if (g_turning.load(std::memory_order_acquire) && !EventBridge::GetSingleton()->IsGamePaused()) {
			static std::atomic<std::uint64_t> nextTurn{ 0 };
			const auto                        now = NowMs();
			auto                              due = nextTurn.load(std::memory_order_relaxed);
			if (now >= due && nextTurn.compare_exchange_strong(due, now + 30)) Post("NpcWatchTurns", WatchTurns);
		}
		if (!g_pendingLive.load(std::memory_order_acquire)) return;
		static std::atomic<std::uint64_t> next{ 0 };
		const auto                        now = NowMs();
		auto                              due = next.load(std::memory_order_relaxed);
		if (now < due || !next.compare_exchange_strong(due, now + 5000)) return;
		Post("NpcRetryUndo", [this]() { ApplyPendingUndo(); });
	}

	void NpcControl::SetGuard(RE::Actor* a_actor, bool a_essential, bool a_value)
	{
		const auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
		if (!base || a_actor->IsPlayerRef()) return;
		const auto wanted = a_essential ? Guard::kEssential : Guard::kProtected;
		const bool had = a_essential ? a_actor->IsEssential() : a_actor->IsProtected();
		EditHot(a_actor->GetFormID(), [&](Hot& a_hot) {
			if (a_hot.guardBase != base->GetFormID()) a_hot.guard = Guard::kNatural;
			a_hot.guardBase = base->GetFormID();
			if (a_value) {
				a_hot.guard = wanted;
			} else if (a_hot.guard == wanted) {
				a_hot.guard = Guard::kNatural;
			} else if (a_hot.guard == Guard::kNatural && had) {
				a_hot.guard = Guard::kNeither;
			}
		});
	}

	void NpcControl::WithGuard(RE::Actor* a_actor, const std::function<void()>& a_fn)
	{
		const GuardScope guard(a_actor);
		a_fn();
	}

	void NpcControl::OnPlayerKey(std::uint32_t a_scanCode)
	{
		if (!g_playerDriven.load(std::memory_order_acquire)) return;
		const auto* map = RE::ControlMap::GetSingleton();
		const auto* names = RE::UserEvents::GetSingleton();
		if (!map || !names) return;
		for (const auto& name : { names->forward, names->back, names->strafeLeft, names->strafeRight }) {
			if (map->GetMappedKey(name, RE::INPUT_DEVICE::kKeyboard) != a_scanCode) continue;
			Post("NpcPlayerTakesOver", []() {
				const auto it = g_cold.find(kPlayerId);
				if (it == g_cold.end() || !it->second.owners.contains(kPackage)) return;
				EndOrder(kPlayerId, it->second, it->second.owners[kPackage], "player");
				ReleaseActor(kPlayerId, kPackage, nullptr);
			});
			return;
		}
	}

	void NpcControl::OnPreLoad()
	{
		std::scoped_lock lk(g_coldLock);
		// Plain memory only: actor values and movement come from the save that is being loaded.
		for (auto& [id, cold] : g_cold) {
			auto* actor = ControllableNpc(id);
			if (!actor) continue;
			if (cold.owners.contains(kSneak)) ClearSneakInputs(actor, cold.sneakWas);
			if (cold.home) WriteHome(actor, *cold.home);
		}
		OnRevert();
	}

	void NpcControl::OnRevert()
	{
		DrivePlayer(false);
		std::scoped_lock lk(g_coldLock);
		AbandonOrders();
		g_cold.clear();
		{
			std::unique_lock hot(g_hotLock);
			g_hot.clear();
			g_hotCount.store(0, std::memory_order_release);
		}
		while (!g_basePackages.empty()) RestoreBasePackages(RE::FormID{ g_basePackages.begin()->first }, false);
		while (!g_baseVoices.empty()) RestoreBaseVoice(RE::FormID{ g_baseVoices.begin()->first });
		DiscardPending();
	}

	void NpcControl::Save(SKSE::SerializationInterface* a_intfc)
	{
		auto list = nlohmann::json::array();
		{
			std::scoped_lock lk(g_coldLock);
			const auto       add = [&](const Undo& a_undo) {
				nlohmann::json entry;
				if (const auto& marker = a_undo.marker) {
					entry = { { "marker", marker->id }, { "x", marker->pos.x }, { "y", marker->pos.y }, { "z", marker->pos.z } };
				} else if (!a_undo.Empty()) {
					auto values = nlohmann::json::array();
					for (const auto& [av, delta] : a_undo.values) values.push_back({ av, delta });
					entry = { { "actor", a_undo.actor }, { "package", a_undo.package }, { "movement", a_undo.movement }, { "sneak", a_undo.sneak },
						{ "values", values }, { "kind", a_undo.kind } };
					if (a_undo.home) entry["home"] = HomeToJson(*a_undo.home);
				} else {
					return;
				}
				entry["since"] = a_undo.since < 0.0f ? Today() : a_undo.since;
				list.push_back(std::move(entry));
			};
			for (const auto& [id, cold] : g_cold) {
				if (cold.order && cold.order->marker) add({ .marker = cold.order->marker });
				Undo undo{ .actor = id, .package = cold.owners.contains(kPackage), .movement = cold.owners.contains(kMovement),
					.sneak = cold.owners.contains(kSneak) && !cold.sneakWas, .home = cold.home, .kind = cold.kind };
				for (const auto& [av, value] : cold.values) undo.values[av] = value.delta;
				add(undo);
			}
			for (const auto& undo : g_pending) add(undo);
		}
		if (list.empty()) return;
		if (!a_intfc->OpenRecord(kRecordType, kVersion)) {
			logger::error("[NpcControl] OpenRecord failed");
			return;
		}
		const auto blob = list.dump();
		const auto len = static_cast<std::uint32_t>(blob.size());
		a_intfc->WriteRecordData(&len, sizeof(len));
		a_intfc->WriteRecordData(blob.data(), len);
	}

	void NpcControl::Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length)
	{
		std::uint32_t len = 0;
		if (a_version != kVersion || a_intfc->ReadRecordData(&len, sizeof(len)) != sizeof(len) || len + sizeof(len) > a_length) {
			logger::error("[NpcControl] unreadable cosave record (version {}); NPC overrides in this save are not undone", a_version);
			return;
		}
		std::string blob(len, '\0');
		if (a_intfc->ReadRecordData(blob.data(), len) != len) return;
		try {
			std::vector<Undo> loaded;
			for (const auto& entry : nlohmann::json::parse(blob)) {
				Undo undo;
				undo.since = entry.value("since", -1.0f);
				if (const auto it = entry.find("marker"); it != entry.end()) {
					undo.marker = Marker{ it->get<RE::FormID>(),
						{ entry.at("x").get<float>(), entry.at("y").get<float>(), entry.at("z").get<float>() } };
					loaded.push_back(std::move(undo));
					continue;
				}
				undo.package = entry.value("package", false);
				if (!a_intfc->ResolveFormID(entry.at("actor").get<RE::FormID>(), undo.actor)) continue;
				if (const auto kind = entry.value("kind", RE::FormID{ 0 }); kind != 0 && !a_intfc->ResolveFormID(kind, undo.kind)) continue;
				undo.movement = entry.value("movement", false);
				undo.sneak = entry.value("sneak", false);
				for (const auto& v : entry.at("values")) undo.values[v.at(0).get<std::uint32_t>()] = v.at(1).get<float>();
				if (const auto it = entry.find("home"); it != entry.end()) {
					Home       home{ 0, { it->at("x").get<float>(), it->at("y").get<float>(), it->at("z").get<float>() }, it->at("rot").get<float>() };
					const auto form = it->at("form").get<RE::FormID>();
					if (form == 0 || a_intfc->ResolveFormID(form, home.form)) undo.home = home;
				}
				loaded.push_back(std::move(undo));
			}
			std::scoped_lock lk(g_coldLock);
			g_pending = std::move(loaded);
		} catch (const std::exception& e) {
			logger::error("[NpcControl] corrupt cosave record: {}", e.what());
		}
	}

	void NpcControl::ApplyPendingUndo()
	{
		std::scoped_lock lk(g_coldLock);
		for (auto& undo : g_pending) {
			if (undo.since < 0.0f) undo.since = Today();
		}
		std::erase_if(g_pending, [](const Undo& a_undo) { return TryUndo(a_undo); });
		g_pendingLive.store(!g_pending.empty(), std::memory_order_release);
	}

	void NpcControl::DiscardPending()
	{
		std::scoped_lock lk(g_coldLock);
		g_pending.clear();
		g_pendingLive.store(false, std::memory_order_release);
	}
}
