# API Capability Matrix — The Elder Python Scrolls (SPF)

Systematic capability audit across the 9 domains specified in `consept.txt` Section 3 & Section 4.

**Status legend:**
- `NATIVE_SUPPORTED` — Implemented and safe via CommonLibSSE-NG on Game Thread.
- `SKSE_SUPPORTED` — Implemented via SKSE64 interfaces (`Task`, `Serialization`, `Messaging`, `Papyrus`).
- `PAPYRUS_SUPPORTED` — Available via Papyrus VM (`SPF_Bridge` / `DispatchStaticCall`).
- `HOOK_REQUIRED` — Requires a custom engine hook (future phase, audited before exposing).
- `EXPERIMENTAL` — Requires extra lifetime/thread verification before stabilizing.
- `UNSUPPORTED` — Unsafe or not reliably available across SE/AE without fragile offsets.
- `UNKNOWN` — Not yet audited.

---

## Domain 1: Actor API (`Player`, `Actors`)

| Capability | Description | Native Engine Source | CommonLib Interface | SKSE / Papyrus Equiv. | Hooks | Threading | Lifetime / Safety | Perf Cost | Runtime | Status |
|---|---|---|---|---|---|---|---|---|---|---|
| Player & Actor Snapshot | FormID, name, level, HP/MP/SP, pos, rot, cell, combat/sneak/dead | `RE::PlayerCharacter`, `RE::Actor` | `Actor::GetLevel`, `AsActorValueOwner`, `GetPosition` | `Actor.psc` | None | Game Thread sync query | Resolved by `FormID` on GT; returns value copy | Low (~5 us) | SE + AE | `NATIVE_SUPPORTED` |
| ActorValue Read (`current/base/permanent`) | Read AV by canonical name | `RE::ActorValueOwner` | `GetActorValue`, `GetBaseActorValue`, `GetPermanentActorValue` | `Actor.GetActorValue` | None | Game Thread sync query | Validated AV enum table | Low | SE + AE | `NATIVE_SUPPORTED` |
| ActorValue Mutate (`restore/damage/mod`) | Safe AV modifications | `RE::ActorValueOwner` | `RestoreActorValue`, `DamageActorValue`, `ModActorValue` | `Actor.RestoreActorValue` | None | Game Thread async post | Bounded queue + session gen check | Low | SE + AE | `NATIVE_SUPPORTED` |
| Race, Factions, Keywords, Perks | Read race/keywords/perks/factions | `RE::TESNPC`, `RE::BGSKeywordForm` | `GetRace`, `HasKeyword`, `HasPerk`, `VisitFactions` | `Actor.HasPerk` | None | Game Thread sync query | Snapshot only | Low | SE + AE | `NATIVE_SUPPORTED` *(compiled; live test pending)* |
| Active Effects list | Inspect `ActiveEffect` entries | `RE::MagicTarget` | `VisitEffects` | `MagicEffect` | None | Game Thread sync query | `ActiveEffect` pointers stay internal | Medium | SE + AE | `NATIVE_SUPPORTED` *(compiled; live test pending)* |
| AI Package / Target / Movement State | Inspect current package & target | `RE::Actor`, `RE::TESPackage` | `GetCurrentPackage`, `currentCombatTarget` | `Actor.GetCombatTarget` | None | Game Thread sync query | Read-only snapshot; mutation restricted | Medium | SE + AE | `NATIVE_SUPPORTED` *(compiled; live test pending)* |

## Domain 2: Forms and Records (`Forms`)

| Capability | Description | Native Engine Source | CommonLib Interface | SKSE / Papyrus Equiv. | Hooks | Threading | Lifetime / Safety | Perf Cost | Runtime | Status |
|---|---|---|---|---|---|---|---|---|---|---|
| Lookup by `FormID` / `EditorID` / `Mod\|LocalID` | Resolve form identity safely | `RE::TESForm`, `RE::TESDataHandler` | `LookupByID`, `LookupByEditorID`, `LookupForm` | `Game.GetFormFromFile` | None | Game Thread sync query | Returns immutable `FormSnapshot`; EditorIDs require Po3 Tweaks or loaded records | Low | SE + AE | `NATIVE_SUPPORTED` |
| Stable Persistent Form Keys | Convert `TESForm` <-> `Plugin\|0xLocalID` | `RE::TESFile`, `RE::TESDataHandler` | `GetFile(0)`, `GetLocalFormID` | `Form.GetFormID` | None | Game Thread | Handles ESL `0xFE` & dynamic `0xFF` | Low | SE + AE | `NATIVE_SUPPORTED` |
| Runtime Record Mutation | Mutate base form fields | `RE::TESBoundObject` etc. | Direct fields | `SKSE` form APIs | None | Game Thread | Session-only unless cosaved; unsafe on arbitrary records | Medium | SE + AE | `EXPERIMENTAL` |
| Runtime New Record Creation | Clone a form without ESP | `TESForm::CreateDuplicateForm` | `FormJournal`, `spf.clone_form` | None | None | Game Thread | Remade after each load from the journal in the cosave; survives a restart with `persistent_clones` | Medium | SE + AE | `EXPERIMENTAL` |

## Domain 3: World and Cell API (`World`)

| Capability | Description | Native Engine Source | CommonLib Interface | SKSE / Papyrus Equiv. | Hooks | Threading | Lifetime / Safety | Perf Cost | Runtime | Status |
|---|---|---|---|---|---|---|---|---|---|---|
| Time, Weather, Player Cell & Worldspace | Game hour, days passed, weather, cell | `RE::Calendar`, `RE::Sky`, `RE::TESObjectCELL` | `Calendar::GetSingleton`, `Sky::GetSingleton` | `Utility.GetCurrentGameTime` | None | Game Thread sync query | Snapshot only | Low | SE + AE | `NATIVE_SUPPORTED` |
| Spatial Reference Query | Enumerate refs in loaded cells | `RE::TES::ForEachReferenceInRange` | `TES::ForEachReferenceInRange` | `Game.FindClosestReference` | None | Game Thread sync query | Bounded & distance-sorted | Medium | SE + AE | `NATIVE_SUPPORTED` *(compiled; live test pending)* |
| Raycast (`bhkWorld::PickObject`) | Pick world reference / hit point | `RE::bhkWorld`, `RE::NiCamera` | `bhkPickData` + `NiCamera` | None | None | Game Thread sync query | Loaded cells only, under the read lock of Havok: `spf.cast_ray` | Medium | SE + AE | `NATIVE_SUPPORTED` |
| Cell Attach/Detach Events | Detect ref cell attach/detach | `ScriptEventSourceHolder` | `TESCellAttachDetachEvent` | None | None | Engine -> EventBridge | Extracts `FormID` + `attached` bool | Low | SE + AE | `NATIVE_SUPPORTED` |

## Domain 4: Combat API

| Capability | Description | Native Engine Source | CommonLib Interface | SKSE / Papyrus Equiv. | Hooks | Threading | Lifetime / Safety | Perf Cost | Runtime | Status |
|---|---|---|---|---|---|---|---|---|---|---|
| Hit / Combat / Death Events | Observe hits, power/sneak/bash/blocked, combat state, death | `ScriptEventSourceHolder` | `TESHitEvent`, `TESCombatEvent`, `TESDeathEvent` | `OnHit`, `OnCombatStateChanged`, `OnDeath` | None | Engine -> EventBridge | Copies `FormID`s + flags before returning | Low | SE + AE | `NATIVE_SUPPORTED` |
| Pre-Hit Damage Modification | Modify or cancel incoming damage before HP subtraction | `Actor::HandleHealthDamage` (`0x104`) | `CombatHook` + lock-free `CombatRuleEngine` | None | VTable `0x104` | Game Thread only (no GIL) | Validated w/ depth guard | Medium | SE + AE | `HOOK_REQUIRED` *(implemented; live test pending)* |

## Domain 5: Magic API

| Capability | Description | Native Engine Source | CommonLib Interface | SKSE / Papyrus Equiv. | Hooks | Threading | Lifetime / Safety | Perf Cost | Runtime | Status |
|---|---|---|---|---|---|---|---|---|---|---|
| Magic Effect Apply Events | Observe magic effects applied to targets | `ScriptEventSourceHolder` | `TESMagicEffectApplyEvent` | `OnMagicEffectApply` | None | Engine -> EventBridge | Extracts target/caster/mgef FormIDs | Low | SE + AE | `NATIVE_SUPPORTED` |
| Cast Spell / Dispel / Add & Remove | Add, remove, cast, dispel spells on actors | `RE::MagicCaster`, `RE::MagicTarget`, `RE::Actor` | `CastSpellImmediate`, `DispelEffect`, `AddSpell` | `Spell.Cast`, `Actor.DispelSpell` | None | Game Thread async post | Validate actor & spell FormID | Low | SE + AE | `NATIVE_SUPPORTED` *(compiled; live test pending)* |

## Domain 6: Inventory and Equipment API

| Capability | Description | Native Engine Source | CommonLib Interface | SKSE / Papyrus Equiv. | Hooks | Threading | Lifetime / Safety | Perf Cost | Runtime | Status |
|---|---|---|---|---|---|---|---|---|---|---|
| Bounded Inventory Enumeration | List items, counts, equipped flag | `RE::TESObjectREFR::GetInventoryChanges` | `GetInventory()` | `SKSE` inventory | None | Game Thread sync query | Bounded item cap (default 256) | Medium | SE + AE | `NATIVE_SUPPORTED` |
| Add / Remove Item | Add or remove items from actor/container | `RE::TESObjectREFR` | `AddObjectToContainer`, `RemoveItem` | `AddItem`, `RemoveItem` | None | Game Thread async post | Validated FormID + count > 0 | Low | SE + AE | `NATIVE_SUPPORTED` |
| Equip / Container Events | Observe equip/unequip and item transfers | `ScriptEventSourceHolder` | `TESEquipEvent`, `TESContainerChangedEvent` | `OnEquipped`, `OnItemAdded` | None | Engine -> EventBridge | Primitive FormIDs + uniqueID | Low | SE + AE | `NATIVE_SUPPORTED` |
| Runtime Equip / Unequip | Equip/unequip item, spell, or shout on actor | `RE::ActorEquipManager` | `EquipObject`, `UnequipObject`, `EquipSpell`, `EquipShout` | `Actor.EquipItem` | None | Game Thread async post | Validated actor & bound object | Low | SE + AE | `NATIVE_SUPPORTED` *(compiled; live test pending)* |

## Domain 7: AI API

| Capability | Description | Native Engine Source | CommonLib Interface | SKSE / Papyrus Equiv. | Hooks | Threading | Lifetime / Safety | Perf Cost | Runtime | Status |
|---|---|---|---|---|---|---|---|---|---|---|
| Detection Level Query | Query stealth detection level | `RE::Actor` | `RequestDetectionLevel` | `GetDetectedBy` | None | Game Thread sync query | Read-only int | Medium | SE + AE | `NATIVE_SUPPORTED` *(compiled; live test pending)* |
| Package Override Injection | Replace AI behavior without ESP package | `Character` vfunc `0x49` | `NpcControl`, `PackageFactory` | None | Yes | Game Thread | Undone on release, unload and load: `spf.npc_control` | Low | 1.5.97, 1.6.1170 | `NATIVE_SUPPORTED` |

## Domain 8: Animation API

| Capability | Description | Native Engine Source | CommonLib Interface | SKSE / Papyrus Equiv. | Hooks | Threading | Lifetime / Safety | Perf Cost | Runtime | Status |
|---|---|---|---|---|---|---|---|---|---|---|
| Graph Variables & Anim Events | Read/write behavior graph vars & trigger anim events | `RE::IAnimationGraphManagerHolder` | `GetGraphVariable*`, `SetGraphVariable*`, `NotifyAnimationGraph` | `SetAnimationVariable*` | None | Game Thread | Safe on loaded 3D | Low | SE + AE | `NATIVE_SUPPORTED` *(compiled; live test pending)* |
| Animation Event Sink | Subscribe to `BSAnimationGraphEvent` | `IAnimationGraphManagerHolder` | `BSTEventSink<BSAnimationGraphEvent>` | `RegisterForAnimationEvent` | Optional per-actor | Engine -> EventBridge | `AnimationEvents`: event `animation` | Medium | SE + AE | `NATIVE_SUPPORTED` |

## Domain 9: Physics API

| Capability | Description | Native Engine Source | CommonLib Interface | SKSE / Papyrus Equiv. | Hooks | Threading | Lifetime / Safety | Perf Cost | Runtime | Status |
|---|---|---|---|---|---|---|---|---|---|---|
| Havok Object Inspection & Impulses | Inspect `bhkRigidBody` / apply impulse | `RE::bhkRigidBody`, `RE::hkpRigidBody` | `bhkWorld` | `ApplyHavokImpulse` | None | Game Thread + Havok world lock | Must never store `bhkRigidBody*` across frames | Medium | SE + AE | `EXPERIMENTAL` *(P2)* |

## Domain 10: Platform Infrastructure (SKSE / Papyrus / Runtime)

| Capability | Description | Native Engine Source | CommonLib Interface | SKSE / Papyrus Equiv. | Hooks | Threading | Lifetime / Safety | Perf Cost | Runtime | Status |
|---|---|---|---|---|---|---|---|---|---|---|
| UI Notifications & Console Print | `Debug.Notification` / `ConsoleLog::Print` | `RE::DebugNotification`, `RE::ConsoleLog` | `RE::DebugNotification`, `ConsoleLog::GetSingleton` | `Debug.Notification` | None | Game Thread async post | Safe UTF-8 string copy | Low | SE + AE | `NATIVE_SUPPORTED` |
| SKSE Serialization Cosave | Persist plugin/Python state in `.skse` | `SKSE::SerializationInterface` | `GetSerializationInterface` | N/A | None | SKSE Serialization callbacks | Atomic JSON blob under `'SPFS'` | Low | SE + AE | `SKSE_SUPPORTED` |
| Papyrus Native Function & Dispatch | `SPF_Bridge` + `DispatchStaticCall` | `RE::BSScript::IVirtualMachine` | `GetPapyrusInterface`, `IVirtualMachine` | Native `.psc` calls | None | Registration at load; Dispatch on GT | Async VM stack execution | Low | SE + AE | `PAPYRUS_SUPPORTED` |
