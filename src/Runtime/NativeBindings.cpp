#include "Runtime/NativeBindings.h"

#include "Core/Config.h"
#include "Core/Diagnostics.h"
#include "Core/Paths.h"
#include "Runtime/AgentSetup.h"
#include "Core/SessionManager.h"
#include "Engine/CombatRuleEngine.h"
#include "Engine/EventBridge.h"
#include "Engine/GameApi.h"
#include "Engine/GameThreadDispatcher.h"
#include "Papyrus/PapyrusBridge.h"
#include "Papyrus/PythonCall.h"
#include "Engine/FormJournal.h"
#include "Persistence/StorageEngine.h"
#include "Runtime/PluginRegistry.h"
#include "Runtime/PythonRuntime.h"
#include "Runtime/RuntimeTelemetry.h"
#include "Runtime/ScriptWatchdog.h"
#include "UI/ControlCenter.h"
#include "UI/CustomUiManager.h"

#pragma warning(push)
#pragma warning(disable : 4127 4456 4457 4458 4459 4996)
#include <pybind11/embed.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#pragma warning(pop)

namespace py = pybind11;

namespace
{
	py::dict Vec3ToDict(const SPF::Engine::Vec3& a_v)
	{
		py::dict d;
		d["x"] = a_v.x;
		d["y"] = a_v.y;
		d["z"] = a_v.z;
		return d;
	}

	py::dict ActorSnapshotToDict(const SPF::Engine::ActorSnapshot& a_snap)
	{
		py::dict d;
		d["form_id"] = a_snap.formId;
		d["stable_key"] = a_snap.stableKey;
		d["name"] = a_snap.name;
		d["editor_id"] = a_snap.editorId;
		d["level"] = a_snap.level;
		d["is_player"] = a_snap.isPlayer;
		d["is_dead"] = a_snap.isDead;
		d["is_in_combat"] = a_snap.isInCombat;
		d["is_sneaking"] = a_snap.isSneaking;
		d["health"] = a_snap.health;
		d["max_health"] = a_snap.maxHealth;
		d["magicka"] = a_snap.magicka;
		d["max_magicka"] = a_snap.maxMagicka;
		d["stamina"] = a_snap.stamina;
		d["max_stamina"] = a_snap.maxStamina;
		d["pos"] = Vec3ToDict(a_snap.pos);
		d["angle"] = Vec3ToDict(a_snap.angle);
		d["cell_form_id"] = a_snap.cellFormId;
		d["cell_name"] = a_snap.cellName;
		d["worldspace_form_id"] = a_snap.worldspaceFormId;
		d["worldspace_name"] = a_snap.worldspaceName;
		d["gold_count"] = a_snap.goldCount;
		d["base_form_id"] = a_snap.baseFormId;
		d["attack_state"] = a_snap.attackState;
		d["sit_sleep_state"] = a_snap.sitSleepState;
		d["weapon_state"] = a_snap.weaponState;
		d["life_state"] = a_snap.lifeState;
		d["is_weapon_drawn"] = a_snap.isWeaponDrawn;
		d["is_running"] = a_snap.isRunning;
		d["is_sprinting"] = a_snap.isSprinting;
		d["is_swimming"] = a_snap.isSwimming;
		d["is_guard"] = a_snap.isGuard;
		d["is_player_teammate"] = a_snap.isPlayerTeammate;
		d["is_essential"] = a_snap.isEssential;
		d["is_protected"] = a_snap.isProtected;
		return d;
	}

	py::dict ActorExtendedToDict(const SPF::Engine::ActorExtendedSnapshot& a_ext)
	{
		py::dict d;
		d["valid"] = a_ext.valid;
		d["form_id"] = a_ext.formId;
		d["race_form_id"] = a_ext.raceFormId;
		d["race_editor_id"] = a_ext.raceEditorId;
		d["race_name"] = a_ext.raceName;
		d["combat_target_form_id"] = a_ext.combatTargetFormId;
		d["current_package_form_id"] = a_ext.currentPackageFormId;
		d["current_package_editor_id"] = a_ext.currentPackageEditorId;
		d["keywords"] = a_ext.keywords;

		py::list factions;
		for (const auto& f : a_ext.factions) {
			py::dict fd;
			fd["form_id"] = f.formId;
			fd["editor_id"] = f.editorId;
			fd["name"] = f.name;
			fd["rank"] = f.rank;
			fd["is_vendor"] = f.isVendor;
			factions.append(std::move(fd));
		}
		d["factions"] = std::move(factions);

		py::list effects;
		for (const auto& ef : a_ext.activeEffects) {
			py::dict ed;
			ed["base_effect_form_id"] = ef.baseEffectFormId;
			ed["base_effect_editor_id"] = ef.baseEffectEditorId;
			ed["name"] = ef.name;
			ed["spell_form_id"] = ef.spellFormId;
			ed["magnitude"] = ef.magnitude;
			ed["duration"] = ef.duration;
			ed["elapsed_seconds"] = ef.elapsedSeconds;
			ed["inactive"] = ef.inactive;
			ed["dispelled"] = ef.dispelled;
			effects.append(std::move(ed));
		}
		d["active_effects"] = std::move(effects);
		d["is_alarmed"] = a_ext.isAlarmed;
		d["is_child"] = a_ext.isChild;
		d["is_in_water"] = a_ext.isInWater;
		d["is_swimming"] = a_ext.isSwimming;
		d["is_ai_enabled"] = a_ext.isAiEnabled;
		d["is_attacking"] = a_ext.isAttacking;
		d["is_blocking"] = a_ext.isBlocking;
		d["is_casting"] = a_ext.isCasting;
		d["is_ghost"] = a_ext.isGhost;
		d["is_in_bleedout"] = a_ext.isInBleedout;
		d["is_on_mount"] = a_ext.isOnMount;
		d["is_over_encumbered"] = a_ext.isOverEncumbered;
		d["is_staggering"] = a_ext.isStaggering;
		d["is_trespassing"] = a_ext.isTrespassing;
		d["is_movement_blocked"] = a_ext.isMovementBlocked;
		d["can_talk_to_player"] = a_ext.canTalkToPlayer;
		d["crime_faction_form_id"] = a_ext.crimeFactionFormId;
		d["crime_faction_editor_id"] = a_ext.crimeFactionEditorId;
		d["equipped_right_form_id"] = a_ext.equippedRightFormId;
		d["equipped_left_form_id"] = a_ext.equippedLeftFormId;
		d["current_ammo_form_id"] = a_ext.currentAmmoFormId;
		d["current_shout_form_id"] = a_ext.currentShoutFormId;
		d["mount_form_id"] = a_ext.mountFormId;
		d["commanding_actor_form_id"] = a_ext.commandingActorFormId;
		d["occupied_furniture_ref_id"] = a_ext.occupiedFurnitureRefId;
		d["occupied_furniture_base_id"] = a_ext.occupiedFurnitureBaseId;
		d["occupied_furniture_editor_id"] = a_ext.occupiedFurnitureEditorId;
		d["current_location_form_id"] = a_ext.currentLocationFormId;
		d["current_location_name"] = a_ext.currentLocationName;
		return d;
	}

	py::dict NearbyRefToDict(const SPF::Engine::NearbyRefSnapshot& a_r)
	{
		py::dict d;
		d["form_id"] = a_r.formId;
		d["stable_key"] = a_r.stableKey;
		d["name"] = a_r.name;
		d["editor_id"] = a_r.editorId;
		d["form_type"] = a_r.formType;
		d["is_actor"] = a_r.isActor;
		d["is_dead"] = a_r.isDead;
		d["distance"] = a_r.distance;
		d["pos"] = Vec3ToDict(a_r.pos);
		d["base_form_id"] = a_r.baseFormId;
		d["base_editor_id"] = a_r.baseEditorId;
		d["base_form_type"] = a_r.baseFormType;
		d["is_disabled"] = a_r.isDisabled;
		d["is_locked"] = a_r.isLocked;
		d["is_3d_loaded"] = a_r.is3dLoaded;
		return d;
	}

	py::list NearbyRefsToList(const std::vector<SPF::Engine::NearbyRefSnapshot>& a_refs)
	{
		py::list out;
		for (const auto& r : a_refs) {
			out.append(NearbyRefToDict(r));
		}
		return out;
	}

	py::dict ActorValueToDict(const SPF::Engine::ActorValueSnapshot& a_av)
	{
		py::dict d;
		d["valid"] = a_av.valid;
		d["name"] = a_av.name;
		d["current"] = a_av.current;
		d["base"] = a_av.base;
		d["permanent"] = a_av.permanent;
		d["max"] = a_av.max;
		return d;
	}

	py::dict FormSnapshotToDict(const SPF::Engine::FormSnapshot& a_form)
	{
		py::dict d;
		d["valid"] = a_form.valid;
		d["form_id"] = a_form.formId;
		d["local_form_id"] = a_form.localFormId;
		d["plugin_name"] = a_form.pluginName;
		d["stable_key"] = a_form.stableKey;
		d["form_type"] = a_form.formType;
		d["editor_id"] = a_form.editorId;
		d["name"] = a_form.name;
		return d;
	}

	py::dict WorldSnapshotToDict(const SPF::Engine::WorldSnapshot& a_world)
	{
		py::dict d;
		d["valid"] = a_world.valid;
		d["game_hour"] = a_world.gameHour;
		d["days_passed"] = a_world.daysPassed;
		d["time_scale"] = a_world.timeScale;
		d["weather_form_id"] = a_world.weatherFormId;
		d["weather_editor_id"] = a_world.weatherEditorId;
		d["cell_form_id"] = a_world.cellFormId;
		d["cell_name"] = a_world.cellName;
		d["worldspace_form_id"] = a_world.worldspaceFormId;
		d["worldspace_name"] = a_world.worldspaceName;
		d["is_interior"] = a_world.isInterior;
		d["location_form_id"] = a_world.locationFormId;
		d["cell_owner_form_id"] = a_world.cellOwnerFormId;
		d["weather_kind"] = a_world.weatherKind;
		d["location_name"] = a_world.locationName;
		return d;
	}

	py::list InventoryToList(const std::vector<SPF::Engine::InventoryItemSnapshot>& a_items)
	{
		py::list out;
		for (const auto& item : a_items) {
			py::dict d;
			d["form_id"] = item.formId;
			d["stable_key"] = item.stableKey;
			d["name"] = item.name;
			d["editor_id"] = item.editorId;
			d["form_type"] = item.formType;
			d["count"] = item.count;
			d["worn"] = item.worn;
			d["is_quest"] = item.isQuest;
			d["is_favorite"] = item.isFavorite;
			d["value"] = item.value;
			out.append(std::move(d));
		}
		return out;
	}

	py::dict QuestSnapshotToDict(const SPF::Engine::QuestSnapshot& a_q)
	{
		py::dict d;
		d["valid"] = a_q.valid;
		d["form_id"] = a_q.formId;
		d["stable_key"] = a_q.stableKey;
		d["editor_id"] = a_q.editorId;
		d["name"] = a_q.name;
		d["current_stage"] = a_q.currentStage;
		d["is_running"] = a_q.isRunning;
		d["is_enabled"] = a_q.isEnabled;
		d["is_completed"] = a_q.isCompleted;
		d["is_active"] = a_q.isActive;
		d["is_starting"] = a_q.isStarting;
		d["is_stopping"] = a_q.isStopping;
		d["is_stopped"] = a_q.isStopped;
		d["executed_stages"] = a_q.executedStages;

		py::list objs;
		for (const auto& obj : a_q.objectives) {
			py::dict od;
			od["index"] = obj.index;
			od["state"] = obj.state;
			od["state_name"] = obj.stateName;
			od["display_text"] = obj.displayText;
			objs.append(std::move(od));
		}
		d["objectives"] = std::move(objs);

		py::list aliases;
		for (const auto& al : a_q.aliases) {
			py::dict ad;
			ad["alias_id"] = al.aliasId;
			ad["name"] = al.name;
			ad["type"] = al.type;
			ad["ref_form_id"] = al.refFormId;
			aliases.append(std::move(ad));
		}
		d["aliases"] = std::move(aliases);
		return d;
	}

	template <typename T>
	py::object OptionalToPy(const std::optional<T>& a_opt)
	{
		return a_opt ? py::object(py::cast(*a_opt)) : py::none();
	}

	py::dict FormDetailsToDict(const SPF::Engine::FormDetailsSnapshot& a_d)
	{
		py::dict d;
		d["valid"] = a_d.valid;
		d["form_id"] = a_d.formId;
		d["local_form_id"] = a_d.localFormId;
		d["plugin_name"] = a_d.pluginName;
		d["stable_key"] = a_d.stableKey;
		d["form_type"] = a_d.formType;
		d["base_form_type"] = a_d.baseFormType;
		d["editor_id"] = a_d.editorId;
		d["name"] = a_d.name;
		d["value"] = a_d.value;
		d["weight"] = a_d.weight;
		d["keywords"] = a_d.keywords;
		d["attack_damage"] = OptionalToPy(a_d.attackDamage);
		d["weapon_speed"] = OptionalToPy(a_d.weaponSpeed);
		d["weapon_reach"] = OptionalToPy(a_d.weaponReach);
		d["weapon_stagger"] = OptionalToPy(a_d.weaponStagger);
		d["crit_damage"] = OptionalToPy(a_d.critDamage);
		d["armor_rating"] = OptionalToPy(a_d.armorRating);
		d["armor_slots"] = OptionalToPy(a_d.armorSlots);
		d["spell_cost"] = OptionalToPy(a_d.spellCost);
		d["spell_charge_time"] = OptionalToPy(a_d.spellChargeTime);
		d["spell_cast_duration"] = OptionalToPy(a_d.spellCastDuration);
		d["spell_range"] = OptionalToPy(a_d.spellRange);
		d["consume_as"] = OptionalToPy(a_d.consumeAs);
		d["model"] = a_d.model;
		d["furniture_use"] = OptionalToPy(a_d.furnitureUse);
		d["furniture_places"] = OptionalToPy(a_d.furniturePlaces);
		d["is_essential"] = OptionalToPy(a_d.isEssential);
		d["is_protected"] = OptionalToPy(a_d.isProtected);
		return d;
	}
}

PYBIND11_MODULE_PYINIT(_spf_native, {})
PYBIND11_MODULE_EXEC(_spf_native, m)
{
	m.doc() = "The Elder Python Scrolls native C++23 bridge";

	// Logging & diagnostics
	m.def("log_debug", [](const std::string& a_msg) {
		logger::debug("[Py] {}", a_msg);
	});
	m.def("log_info", [](const std::string& a_msg) {
		logger::info("[Py] {}", a_msg);
	});
	m.def("log_warn", [](const std::string& a_msg) {
		logger::warn("[Py] {}", a_msg);
		SPF::Core::Diagnostics::GetSingleton()->Record("warn", "Python", a_msg);
	});
	m.def("log_error", [](const std::string& a_msg) {
		logger::error("[Py] {}", a_msg);
		SPF::Core::Diagnostics::GetSingleton()->Record("error", "Python", a_msg);
	});
	m.def("report_diagnostic", [](const std::string& a_level, const std::string& a_category, const std::string& a_msg) {
		auto* diag = SPF::Core::Diagnostics::GetSingleton();
		diag->Record(a_level, a_category, a_msg);
		if (a_level == "error" || a_category == "PythonError") {
			diag->AddPythonError();
		}
	});
	m.def("module_log_push", [](const std::string& a_module, const std::string& a_kind, const std::string& a_text) {
		SPF::Runtime::RuntimeTelemetry::GetSingleton()->PushModuleLog(a_module, a_kind, a_text);
	});
	m.def("module_log_read", [](const std::string& a_module) {
		std::vector<std::tuple<std::string, std::string, std::string>> out;
		for (auto& line : SPF::Runtime::RuntimeTelemetry::GetSingleton()->GetModuleLog(a_module)) out.emplace_back(line.time, line.kind, line.text);
		return out;
	});
	m.def("module_log_clear", [](const std::string& a_module) {
		SPF::Runtime::RuntimeTelemetry::GetSingleton()->ClearModuleLog(a_module);
	});
	m.def("move_to_recycle_bin", [](const std::string& a_path) -> std::string {
		return SPF::Core::Paths::MoveToRecycleBin(SPF::Core::Paths::Utf8ToWide(a_path));
	});
	m.def("resolve_real_path", [](const std::string& a_path) -> std::string {
		using P = SPF::Core::Paths;
		return P::PathToUtf8(P::ResolveRealFile(P::Utf8ToWide(a_path)));
	});
	m.def("add_reload_count", []() {
		SPF::Core::Diagnostics::GetSingleton()->AddReload();
	});
	m.def(
		"publish_runtime_state",
		[](const std::string& a_modulesJson, const std::string& a_mechanicsJson, const std::string& a_categoriesJson) {
			SPF::Runtime::RuntimeTelemetry::GetSingleton()->PublishPythonState(a_modulesJson, a_mechanicsJson, a_categoriesJson);
		},
		py::arg("modules_json"), py::arg("mechanics_json"), py::arg("categories_json") = "[]");

	// Environment, session & telemetry
	m.def("get_paths", []() {
		py::dict d;
		d["plugin_dir"] = SPF::Core::Paths::PathToUtf8(SPF::Core::Paths::GetPluginDllDir());
		d["data_root"] = SPF::Core::Paths::PathToUtf8(SPF::Core::Paths::GetDataRootDir());
		d["scripts_dir"] = SPF::Core::Paths::PathToUtf8(SPF::Core::Paths::GetScriptsDir());
		d["lib_dir"] = SPF::Core::Paths::PathToUtf8(SPF::Core::Paths::GetLibDir());
		d["storage_dir"] = SPF::Core::Paths::PathToUtf8(SPF::Core::Paths::GetStorageDir());
		d["bundled_python_dir"] = SPF::Core::Paths::PathToUtf8(SPF::Core::Paths::GetBundledPythonDir());
		d["config_path"] = SPF::Core::Paths::PathToUtf8(SPF::Core::Paths::GetConfigPath());
		d["agent_dir"] = SPF::Core::Paths::PathToUtf8(SPF::Runtime::AgentSetup::LinkFolder());
		return d;
	});

	m.def("get_config", []() {
		const auto cfg = SPF::Core::ConfigManager::GetSingleton()->Get();
		py::dict d;
		d["enabled"] = cfg.enabled;
		d["scripts_dir"] = cfg.scriptsDir;
		d["hot_reload"] = cfg.hotReload;
		d["debounce_ms"] = cfg.debounceMs;
		d["write_bytecode"] = cfg.writeBytecode;
		d["combat_hook_enabled"] = cfg.combatHookEnabled;
		d["game_thread_budget_us"] = cfg.gameThreadBudgetUs;
		d["sync_query_timeout_ms"] = cfg.syncQueryTimeoutMs;
		d["max_event_queue"] = cfg.maxEventQueue;
		d["max_task_queue"] = cfg.maxTaskQueue;
		d["event_batch_size"] = cfg.eventBatchSize;
		d["default_trust_level"] = cfg.defaultTrustLevel;
		d["trusted_modules"] = cfg.trustedModules;
		d["handler_timeout_ms"] = cfg.handlerTimeoutMs;
		d["quarantine_error_streak"] = cfg.quarantineErrorStreak;
		d["quarantine_timeouts"] = cfg.quarantineTimeouts;
		d["log_level"] = cfg.logLevel;
		d["ui_enabled"] = cfg.uiEnabled;
		d["ui_toggle_vk"] = cfg.uiToggleVk;
		d["ui_toggle_shift"] = cfg.uiToggleShift;
		d["ui_toggle_ctrl"] = cfg.uiToggleCtrl;
		d["ui_toggle_alt"] = cfg.uiToggleAlt;
		d["ui_scale"] = cfg.uiScale;
		return d;
	});

	m.def("get_session_info", []() {
		auto* sm = SPF::Core::SessionManager::GetSingleton();
		py::dict d;
		d["generation"] = sm->Generation();
		d["in_game"] = sm->IsInGame();
		return d;
	});

	m.def("is_game_paused", []() {
		return SPF::Engine::EventBridge::GetSingleton()->IsGamePaused();
	});

	m.def("get_perf_snapshot", []() {
		const auto perf = SPF::Core::Diagnostics::GetSingleton()->GetPerfSnapshot();
		py::dict d;
		d["events_received"] = perf.eventsReceived;
		d["events_dropped"] = perf.eventsDropped;
		d["tasks_queued"] = perf.tasksQueued;
		d["tasks_executed"] = perf.tasksExecuted;
		d["tasks_dropped"] = perf.tasksDropped;
		d["sync_queries"] = perf.syncQueries;
		d["sync_query_timeouts"] = perf.syncQueryTimeouts;
		d["last_game_thread_drain_us"] = perf.lastGameThreadDrainUs;
		d["max_game_thread_drain_us"] = perf.maxGameThreadDrainUs;
		d["reload_count"] = perf.reloadCount;
		d["python_errors"] = perf.pythonErrors;
		d["event_queue_depth"] = SPF::Engine::EventBridge::GetSingleton()->QueueDepth();
		d["task_queue_depth"] = SPF::Engine::GameThreadDispatcher::GetSingleton()->QueueDepth();
		return d;
	});

	m.def("get_recent_diagnostics", [](std::size_t a_limit) {
		const auto entries = SPF::Core::Diagnostics::GetSingleton()->Recent(a_limit);
		py::list out;
		for (const auto& entry : entries) {
			py::dict d;
			d["timestamp_ms"] = entry.timestampMs;
			d["level"] = entry.level;
			d["category"] = entry.category;
			d["message"] = entry.message;
			out.append(std::move(d));
		}
		return out;
	}, py::arg("limit") = 64);

	// Sync read queries (ALWAYS release Python GIL before dispatching onto GameThreadDispatcher!)
	m.def("get_player", []() -> py::object {
		std::optional<SPF::Engine::ActorSnapshot> snap;
		{
			SPF::Runtime::WorkerRelease release;
			snap = SPF::Engine::GameApi::GetPlayerSnapshot();
		}
		return (snap && snap->formId != 0) ? py::object(ActorSnapshotToDict(*snap)) : py::none();
	});

	m.def("get_actor", [](std::uint32_t a_formId) -> py::object {
		std::optional<SPF::Engine::ActorSnapshot> snap;
		{
			SPF::Runtime::WorkerRelease release;
			snap = SPF::Engine::GameApi::GetActorSnapshot(a_formId);
		}
		return (snap && snap->formId != 0) ? py::object(ActorSnapshotToDict(*snap)) : py::none();
	}, py::arg("form_id"));

	m.def("get_actor_extended", [](std::uint32_t a_formId) -> py::object {
		std::optional<SPF::Engine::ActorExtendedSnapshot> snap;
		{
			SPF::Runtime::WorkerRelease release;
			snap = SPF::Engine::GameApi::GetActorExtendedSnapshot(a_formId);
		}
		return (snap && snap->valid) ? py::object(ActorExtendedToDict(*snap)) : py::none();
	}, py::arg("form_id"));

	m.def("has_perk", [](std::uint32_t a_actorId, std::uint32_t a_perkId) -> py::object {
		std::optional<bool> res;
		{
			SPF::Runtime::WorkerRelease release;
			res = SPF::Engine::GameApi::HasPerk(a_actorId, a_perkId);
		}
		return res ? py::object(py::bool_(*res)) : py::none();
	}, py::arg("actor_id"), py::arg("perk_id"));

	m.def("has_spell", [](std::uint32_t a_actorId, std::uint32_t a_spellId) -> py::object {
		std::optional<bool> res;
		{
			SPF::Runtime::WorkerRelease release;
			res = SPF::Engine::GameApi::HasSpell(a_actorId, a_spellId);
		}
		return res ? py::object(py::bool_(*res)) : py::none();
	}, py::arg("actor_id"), py::arg("spell_id"));

	m.def("has_keyword", [](std::uint32_t a_actorId, const std::string& a_kwEditorId) -> py::object {
		std::optional<bool> res;
		{
			SPF::Runtime::WorkerRelease release;
			res = SPF::Engine::GameApi::HasKeyword(a_actorId, a_kwEditorId);
		}
		return res ? py::object(py::bool_(*res)) : py::none();
	}, py::arg("actor_id"), py::arg("keyword_editor_id"));

	m.def("get_detection_level", [](std::uint32_t a_observerId, std::uint32_t a_targetId) -> py::object {
		std::optional<std::int32_t> res;
		{
			SPF::Runtime::WorkerRelease release;
			res = SPF::Engine::GameApi::GetDetectionLevel(a_observerId, a_targetId);
		}
		return res ? py::object(py::int_(*res)) : py::none();
	}, py::arg("observer_id"), py::arg("target_id"));

	m.def("get_references_in_range", [](std::uint32_t a_originId, float a_radius, std::size_t a_maxResults, bool a_actorsOnly, std::vector<std::uint8_t> a_baseFormTypes, bool a_includeDisabled) -> py::object {
		std::optional<std::vector<SPF::Engine::NearbyRefSnapshot>> refs;
		{
			SPF::Runtime::WorkerRelease release;
			refs = SPF::Engine::GameApi::GetReferencesInRange(a_originId, a_radius, a_maxResults, a_actorsOnly, std::move(a_baseFormTypes), a_includeDisabled);
		}
		return refs ? py::object(NearbyRefsToList(*refs)) : py::none();
	}, py::arg("origin_id"), py::arg("radius") = 1024.0f, py::arg("max_results") = 64, py::arg("actors_only") = false,
		py::arg("base_form_types") = std::vector<std::uint8_t>{}, py::arg("include_disabled") = false);

	m.def("get_crosshair_ref", []() -> py::object {
		std::optional<SPF::Engine::NearbyRefSnapshot> snap;
		{
			SPF::Runtime::WorkerRelease release;
			snap = SPF::Engine::GameApi::GetCrosshairRef();
		}
		return (snap && snap->formId != 0) ? py::object(NearbyRefToDict(*snap)) : py::none();
	});

	m.def("get_projectiles", [](std::uint32_t a_shooterId, std::uint32_t a_maxResults) -> py::object {
		std::optional<std::vector<SPF::Engine::ProjectileSnapshot>> snaps;
		{
			SPF::Runtime::WorkerRelease release;
			snaps = SPF::Engine::GameApi::GetProjectiles(a_shooterId, a_maxResults);
		}
		if (!snaps) {
			return py::none();
		}
		auto v3 = [](const float* a) { return py::dict(py::arg("x") = a[0], py::arg("y") = a[1], py::arg("z") = a[2]); };
		py::list out;
		for (const auto& s : *snaps) {
			py::dict d;
			d["ref_id"] = s.refId;
			d["base_id"] = s.baseId;
			d["shooter_id"] = s.shooterId;
			d["kind"] = s.kind;
			d["pos"] = v3(s.pos);
			d["velocity"] = v3(s.velocity);
			d["living_time"] = s.livingTime;
			d["distance_moved"] = s.distanceMoved;
			d["has_impact"] = s.hasImpact;
			d["impact_pos"] = v3(s.impactPos);
			d["impact_ref_id"] = s.impactRefId;
			out.append(std::move(d));
		}
		return out;
	}, py::arg("shooter_id") = 0, py::arg("max_results") = 16);

	m.def("get_camera", []() -> py::object {
		std::optional<SPF::Engine::CameraSnapshot> snap;
		{
			SPF::Runtime::WorkerRelease release;
			snap = SPF::Engine::GameApi::GetCamera();
		}
		if (!snap || !snap->valid) {
			return py::none();
		}
		py::dict d;
		d["pos"] = py::dict(py::arg("x") = snap->pos[0], py::arg("y") = snap->pos[1], py::arg("z") = snap->pos[2]);
		d["forward"] = py::dict(py::arg("x") = snap->forward[0], py::arg("y") = snap->forward[1], py::arg("z") = snap->forward[2]);
		d["first_person"] = snap->firstPerson;
		return d;
	});

	m.def("get_graph_var_float", [](std::uint32_t a_actorId, const std::string& a_varName) -> py::object {
		std::optional<float> res;
		{
			SPF::Runtime::WorkerRelease release;
			res = SPF::Engine::GameApi::GetGraphVariableFloat(a_actorId, a_varName);
		}
		return res ? py::object(py::float_(*res)) : py::none();
	}, py::arg("actor_id"), py::arg("var_name"));

	m.def("get_graph_var_int", [](std::uint32_t a_actorId, const std::string& a_varName) -> py::object {
		std::optional<std::int32_t> res;
		{
			SPF::Runtime::WorkerRelease release;
			res = SPF::Engine::GameApi::GetGraphVariableInt(a_actorId, a_varName);
		}
		return res ? py::object(py::int_(*res)) : py::none();
	}, py::arg("actor_id"), py::arg("var_name"));

	m.def("get_graph_var_bool", [](std::uint32_t a_actorId, const std::string& a_varName) -> py::object {
		std::optional<bool> res;
		{
			SPF::Runtime::WorkerRelease release;
			res = SPF::Engine::GameApi::GetGraphVariableBool(a_actorId, a_varName);
		}
		return res ? py::object(py::bool_(*res)) : py::none();
	}, py::arg("actor_id"), py::arg("var_name"));

	m.def("get_actor_value", [](std::uint32_t a_formId, const std::string& a_avName) -> py::object {
		std::optional<SPF::Engine::ActorValueSnapshot> snap;
		{
			SPF::Runtime::WorkerRelease release;
			snap = SPF::Engine::GameApi::GetActorValue(a_formId, a_avName);
		}
		return (snap && snap->valid) ? py::object(ActorValueToDict(*snap)) : py::none();
	}, py::arg("form_id"), py::arg("av_name"));

	m.def("lookup_form", [](std::uint32_t a_formId) -> py::object {
		std::optional<SPF::Engine::FormSnapshot> snap;
		{
			SPF::Runtime::WorkerRelease release;
			snap = SPF::Engine::GameApi::LookupForm(a_formId);
		}
		return (snap && snap->valid) ? py::object(FormSnapshotToDict(*snap)) : py::none();
	}, py::arg("form_id"));

	m.def("game_language", []() -> std::string {
		const auto* setting = RE::GetINISetting("sLanguage:General");
		const char* text = setting && setting->GetType() == RE::Setting::Type::kString ? setting->GetString() : nullptr;
		return text ? text : "";
	});

	m.def("lookup_form_by_editor_id", [](const std::string& a_editorId) -> py::object {
		std::optional<SPF::Engine::FormSnapshot> snap;
		{
			SPF::Runtime::WorkerRelease release;
			snap = SPF::Engine::GameApi::LookupFormByEditorId(a_editorId);
		}
		return (snap && snap->valid) ? py::object(FormSnapshotToDict(*snap)) : py::none();
	}, py::arg("editor_id"));

	m.def("lookup_form_by_mod_and_id", [](const std::string& a_plugin, std::uint32_t a_localId) -> py::object {
		std::optional<SPF::Engine::FormSnapshot> snap;
		{
			SPF::Runtime::WorkerRelease release;
			snap = SPF::Engine::GameApi::LookupFormByModAndId(a_plugin, a_localId);
		}
		return (snap && snap->valid) ? py::object(FormSnapshotToDict(*snap)) : py::none();
	}, py::arg("plugin_name"), py::arg("local_form_id"));

	m.def("lookup_form_by_stable_key", [](const std::string& a_stableKey) -> py::object {
		std::optional<SPF::Engine::FormSnapshot> snap;
		{
			SPF::Runtime::WorkerRelease release;
			snap = SPF::Engine::GameApi::LookupFormByStableKey(a_stableKey);
		}
		return (snap && snap->valid) ? py::object(FormSnapshotToDict(*snap)) : py::none();
	}, py::arg("stable_key"));

	m.def("get_world", []() -> py::object {
		std::optional<SPF::Engine::WorldSnapshot> snap;
		{
			SPF::Runtime::WorkerRelease release;
			snap = SPF::Engine::GameApi::GetWorldSnapshot();
		}
		return (snap && snap->valid) ? py::object(WorldSnapshotToDict(*snap)) : py::none();
	});

	m.def("get_inventory", [](std::uint32_t a_formId, std::size_t a_limit) -> py::object {
		std::optional<std::vector<SPF::Engine::InventoryItemSnapshot>> items;
		{
			SPF::Runtime::WorkerRelease release;
			items = SPF::Engine::GameApi::GetInventory(a_formId, a_limit);
		}
		return items ? py::object(InventoryToList(*items)) : py::none();
	}, py::arg("form_id"), py::arg("limit") = 256);

	m.def("place_at_me", [](std::uint32_t a_anchorId, std::uint32_t a_baseFormId, bool a_forcePersist, bool a_initiallyDisabled) -> py::object {
		std::optional<SPF::Engine::NearbyRefSnapshot> snap;
		{
			SPF::Runtime::WorkerRelease release;
			snap = SPF::Engine::GameApi::PlaceAtMe(a_anchorId, a_baseFormId, a_forcePersist, a_initiallyDisabled);
		}
		return (snap && snap->formId != 0) ? py::object(NearbyRefToDict(*snap)) : py::none();
	}, py::arg("anchor_id"), py::arg("base_form_id"), py::arg("force_persist") = false, py::arg("initially_disabled") = false);

	m.def("is_in_dialogue_with_player", [](std::uint32_t a_actorId) -> py::object {
		std::optional<bool> res;
		{
			SPF::Runtime::WorkerRelease release;
			res = SPF::Engine::GameApi::IsInDialogueWithPlayer(a_actorId);
		}
		return res ? py::object(py::bool_(*res)) : py::none();
	}, py::arg("actor_id") = 0);

	m.def("get_dialogue_speaker", []() -> py::object {
		std::optional<SPF::Engine::NearbyRefSnapshot> snap;
		{
			SPF::Runtime::WorkerRelease release;
			snap = SPF::Engine::GameApi::GetDialogueSpeaker();
		}
		return (snap && snap->formId != 0) ? py::object(NearbyRefToDict(*snap)) : py::none();
	});

	m.def("get_quest", [](std::uint32_t a_questId) -> py::object {
		std::optional<SPF::Engine::QuestSnapshot> snap;
		{
			SPF::Runtime::WorkerRelease release;
			snap = SPF::Engine::GameApi::GetQuestSnapshot(a_questId);
		}
		return (snap && snap->valid) ? py::object(QuestSnapshotToDict(*snap)) : py::none();
	}, py::arg("quest_id"));

	m.def("is_quest_stage_done", [](std::uint32_t a_questId, std::uint16_t a_stage) -> py::object {
		std::optional<bool> res;
		{
			SPF::Runtime::WorkerRelease release;
			res = SPF::Engine::GameApi::IsQuestStageDone(a_questId, a_stage);
		}
		return res ? py::object(py::bool_(*res)) : py::none();
	}, py::arg("quest_id"), py::arg("stage"));

	m.def("get_quest_alias_ref", [](std::uint32_t a_questId, std::uint32_t a_aliasId, const std::string& a_aliasName) -> py::object {
		std::optional<SPF::Engine::NearbyRefSnapshot> snap;
		{
			SPF::Runtime::WorkerRelease release;
			snap = SPF::Engine::GameApi::GetQuestAliasRef(a_questId, a_aliasId, a_aliasName);
		}
		return (snap && snap->formId != 0) ? py::object(NearbyRefToDict(*snap)) : py::none();
	}, py::arg("quest_id"), py::arg("alias_id") = 0, py::arg("alias_name") = "");

	m.def("get_global_value", [](std::uint32_t a_globalId) -> py::object {
		std::optional<float> res;
		{
			SPF::Runtime::WorkerRelease release;
			res = SPF::Engine::GameApi::GetGlobalValue(a_globalId);
		}
		return res ? py::object(py::float_(*res)) : py::none();
	}, py::arg("global_id"));

	m.def("get_faction_rank", [](std::uint32_t a_actorId, std::uint32_t a_factionId) -> py::object {
		std::optional<std::int32_t> res;
		{
			SPF::Runtime::WorkerRelease release;
			res = SPF::Engine::GameApi::GetFactionRank(a_actorId, a_factionId);
		}
		return res ? py::object(py::int_(*res)) : py::none();
	}, py::arg("actor_id"), py::arg("faction_id"));

	m.def("get_form_details", [](std::uint32_t a_formId) -> py::object {
		std::optional<SPF::Engine::FormDetailsSnapshot> snap;
		{
			SPF::Runtime::WorkerRelease release;
			snap = SPF::Engine::GameApi::GetFormDetails(a_formId);
		}
		return (snap && snap->valid) ? py::object(FormDetailsToDict(*snap)) : py::none();
	}, py::arg("form_id"));

	m.def("clone_form", [](std::uint32_t a_templateFormId, const std::string& a_editorId) -> py::object {
		std::optional<SPF::Engine::FormSnapshot> snap;
		{
			SPF::Runtime::WorkerRelease release;
			snap = SPF::Engine::GameApi::CloneForm(a_templateFormId, a_editorId);
		}
		return (snap && snap->valid) ? py::object(FormSnapshotToDict(*snap)) : py::none();
	}, py::arg("template_form_id"), py::arg("editor_id") = "");

	// Async validated mutations
	m.def("restore_actor_value", &SPF::Engine::GameApi::RestoreActorValue,
		py::arg("form_id"), py::arg("av_name"), py::arg("amount"));
	m.def("damage_actor_value", &SPF::Engine::GameApi::DamageActorValue,
		py::arg("form_id"), py::arg("av_name"), py::arg("amount"));
	m.def("mod_actor_value", &SPF::Engine::GameApi::ModActorValue,
		py::arg("form_id"), py::arg("av_name"), py::arg("amount"));
	m.def("show_notification", &SPF::Engine::GameApi::ShowNotification, py::arg("text"));
	m.def("print_console", &SPF::Engine::GameApi::PrintConsole, py::arg("text"));
	m.def("add_item", &SPF::Engine::GameApi::AddItem,
		py::arg("actor_id"), py::arg("item_id"), py::arg("count"), py::arg("silent") = true);
	m.def("remove_item", &SPF::Engine::GameApi::RemoveItem,
		py::arg("actor_id"), py::arg("item_id"), py::arg("count"), py::arg("silent") = true);

	m.def("add_spell", &SPF::Engine::GameApi::AddSpell, py::arg("actor_id"), py::arg("spell_id"));
	m.def("remove_spell", &SPF::Engine::GameApi::RemoveSpell, py::arg("actor_id"), py::arg("spell_id"));
	m.def("cast_spell", &SPF::Engine::GameApi::CastSpell,
		py::arg("caster_id"), py::arg("spell_id"), py::arg("target_id") = 0,
		py::arg("effectiveness") = 1.0f, py::arg("magnitude_override") = 0.0f);
	m.def("dispel_spell", &SPF::Engine::GameApi::DispelSpell,
		py::arg("actor_id"), py::arg("spell_id"), py::arg("caster_id") = 0);
	m.def("equip_item", &SPF::Engine::GameApi::EquipItem,
		py::arg("actor_id"), py::arg("item_id"), py::arg("count") = 1, py::arg("force") = false, py::arg("silent") = false);
	m.def("unequip_item", &SPF::Engine::GameApi::UnequipItem,
		py::arg("actor_id"), py::arg("item_id"), py::arg("count") = 1, py::arg("force") = false, py::arg("silent") = false);
	m.def("equip_spell", &SPF::Engine::GameApi::EquipSpell,
		py::arg("actor_id"), py::arg("spell_id"), py::arg("equip_slot_id") = 0);
	m.def("equip_shout", &SPF::Engine::GameApi::EquipShout,
		py::arg("actor_id"), py::arg("shout_id"));
	m.def("set_graph_var_float", &SPF::Engine::GameApi::SetGraphVariableFloat,
		py::arg("actor_id"), py::arg("var_name"), py::arg("value"));
	m.def("set_graph_var_int", &SPF::Engine::GameApi::SetGraphVariableInt,
		py::arg("actor_id"), py::arg("var_name"), py::arg("value"));
	m.def("set_graph_var_bool", &SPF::Engine::GameApi::SetGraphVariableBool,
		py::arg("actor_id"), py::arg("var_name"), py::arg("value"));
	m.def("send_animation_event", &SPF::Engine::GameApi::SendAnimationEvent,
		py::arg("actor_id"), py::arg("event_name"));

	m.def("set_position", &SPF::Engine::GameApi::SetPosition,
		py::arg("ref_id"), py::arg("x"), py::arg("y"), py::arg("z"));
	m.def("set_angle", &SPF::Engine::GameApi::SetAngle,
		py::arg("ref_id"), py::arg("x"), py::arg("y"), py::arg("z"));
	m.def("move_to", &SPF::Engine::GameApi::MoveTo,
		py::arg("ref_id"), py::arg("target_ref_id"),
		py::arg("offset_x") = 0.0f, py::arg("offset_y") = 0.0f, py::arg("offset_z") = 0.0f);
	m.def("set_scale", &SPF::Engine::GameApi::SetScale,
		py::arg("ref_id"), py::arg("scale"));
	m.def("set_disabled", &SPF::Engine::GameApi::SetDisabled,
		py::arg("ref_id"), py::arg("disabled") = true);
	m.def("delete_reference", &SPF::Engine::GameApi::DeleteReference,
		py::arg("ref_id"));
	m.def("evaluate_package", &SPF::Engine::GameApi::EvaluatePackage,
		py::arg("actor_id"), py::arg("immediate") = false, py::arg("reset_ai") = false);
	m.def("start_combat", &SPF::Engine::GameApi::StartCombat,
		py::arg("actor_id"), py::arg("target_id"));
	m.def("stop_combat", &SPF::Engine::GameApi::StopCombat,
		py::arg("actor_id"));
	m.def("start_quest", &SPF::Engine::GameApi::StartQuest,
		py::arg("quest_id"));
	m.def("stop_quest", &SPF::Engine::GameApi::StopQuest,
		py::arg("quest_id"));
	m.def("reset_quest", &SPF::Engine::GameApi::ResetQuest,
		py::arg("quest_id"));
	m.def("force_ref_into_alias", &SPF::Engine::GameApi::ForceRefIntoAlias,
		py::arg("quest_id"), py::arg("alias_id"), py::arg("ref_id"), py::arg("alias_name") = "");

	m.def("set_global_value", &SPF::Engine::GameApi::SetGlobalValue,
		py::arg("global_id"), py::arg("value"));
	m.def("set_game_hour", &SPF::Engine::GameApi::SetGameHour, py::arg("hour"));
	m.def("set_time_scale", &SPF::Engine::GameApi::SetTimeScale, py::arg("scale"));
	m.def("set_faction_rank", &SPF::Engine::GameApi::SetFactionRank,
		py::arg("actor_id"), py::arg("faction_id"), py::arg("rank"));
	m.def("remove_from_faction", &SPF::Engine::GameApi::RemoveFromFaction,
		py::arg("actor_id"), py::arg("faction_id"));
	m.def("force_weather", &SPF::Engine::GameApi::ForceWeather,
		py::arg("weather_id"), py::arg("override") = true);
	m.def("release_weather_override", &SPF::Engine::GameApi::ReleaseWeatherOverride);
	m.def("set_activation_blocked", &SPF::Engine::GameApi::SetActivationBlocked,
		py::arg("ref_id"), py::arg("blocked") = true);
	m.def("set_essential", &SPF::Engine::GameApi::SetEssential,
		py::arg("actor_or_npc_id"), py::arg("essential") = true);
	m.def("set_protected", &SPF::Engine::GameApi::SetProtected,
		py::arg("actor_or_npc_id"), py::arg("protected") = true);
	m.def("set_form_name", &SPF::Engine::GameApi::SetFormName,
		py::arg("form_id"), py::arg("name"));
	m.def("set_form_value", &SPF::Engine::GameApi::SetFormValue,
		py::arg("form_id"), py::arg("value"));
	m.def("set_form_weight", &SPF::Engine::GameApi::SetFormWeight,
		py::arg("form_id"), py::arg("weight"));
	m.def("add_keyword_to_form", &SPF::Engine::GameApi::AddKeywordToForm,
		py::arg("form_id"), py::arg("keyword"));
	m.def("remove_keyword_from_form", &SPF::Engine::GameApi::RemoveKeywordFromForm,
		py::arg("form_id"), py::arg("keyword"));
	m.def("edit_weapon", &SPF::Engine::GameApi::EditWeapon,
		py::arg("weapon_id"),
		py::arg("damage") = std::nullopt,
		py::arg("speed") = std::nullopt,
		py::arg("reach") = std::nullopt,
		py::arg("stagger") = std::nullopt,
		py::arg("crit_damage") = std::nullopt);
	m.def("edit_armor", &SPF::Engine::GameApi::EditArmor,
		py::arg("armor_id"), py::arg("armor_rating"));
	m.def("edit_spell", &SPF::Engine::GameApi::EditSpell,
		py::arg("spell_id"),
		py::arg("cost_override") = std::nullopt,
		py::arg("charge_time") = std::nullopt,
		py::arg("cast_duration") = std::nullopt,
		py::arg("range_val") = std::nullopt);

	// Combat pre-damage rule engine
	m.def("combat_add_rule", [](
		const std::string& a_id,
		std::uint32_t      a_targetFormId,
		std::uint32_t      a_attackerFormId,
		bool               a_targetPlayerOnly,
		bool               a_attackerPlayerOnly,
		float              a_multiplier,
		float              a_flatDelta,
		bool               a_cancel,
		std::uint64_t      a_durationMs,
		bool               a_sessionBound,
		const std::string& a_owner) {
		std::uint64_t expiresMs = 0;
		if (a_durationMs > 0) {
			const auto nowMs = static_cast<std::uint64_t>(
				std::chrono::duration_cast<std::chrono::milliseconds>(
					std::chrono::system_clock::now().time_since_epoch())
					.count());
			expiresMs = nowMs + a_durationMs;
		}
		SPF::Engine::CombatRuleEngine::GetSingleton()->AddOrUpdateRule(SPF::Engine::DamageRule{
			a_id,
			a_targetFormId,
			a_attackerFormId,
			a_targetPlayerOnly,
			a_attackerPlayerOnly,
			a_multiplier,
			a_flatDelta,
			a_cancel,
			expiresMs,
			a_sessionBound,
			a_owner
		});
	},
		py::arg("rule_id"),
		py::arg("target_form_id") = 0,
		py::arg("attacker_form_id") = 0,
		py::arg("target_player_only") = false,
		py::arg("attacker_player_only") = false,
		py::arg("multiplier") = 1.0f,
		py::arg("flat_delta") = 0.0f,
		py::arg("cancel") = false,
		py::arg("duration_ms") = 0,
		py::arg("session_bound") = true,
		py::arg("owner") = "");

	m.def("combat_remove_rule", [](const std::string& a_id) {
		return SPF::Engine::CombatRuleEngine::GetSingleton()->RemoveRule(a_id);
	}, py::arg("rule_id"));

	m.def("combat_clear_owner_rules", [](const std::string& a_owner) {
		return SPF::Engine::CombatRuleEngine::GetSingleton()->ClearOwnerRules(a_owner);
	}, py::arg("owner"));

	m.def("combat_clear_rules", []() {
		SPF::Engine::CombatRuleEngine::GetSingleton()->ClearAllRules();
	});

	m.def("combat_list_rules", []() {
		const auto rules = SPF::Engine::CombatRuleEngine::GetSingleton()->ListRules();
		py::list out;
		for (const auto& r : rules) {
			py::dict d;
			d["id"] = r.id;
			d["target_form_id"] = r.targetFormId;
			d["attacker_form_id"] = r.attackerFormId;
			d["target_player_only"] = r.targetPlayerOnly;
			d["attacker_player_only"] = r.attackerPlayerOnly;
			d["multiplier"] = r.multiplier;
			d["flat_delta"] = r.flatDelta;
			d["cancel"] = r.cancel;
			d["expires_ms"] = r.expiresMs;
			d["session_bound"] = r.sessionBound;
			d["owner"] = r.owner;
			out.append(std::move(d));
		}
		return out;
	});

	// Papyrus bridge
	m.def("dispatch_papyrus_static", &SPF::Papyrus::PapyrusBridge::DispatchStaticCall,
		py::arg("script_name"), py::arg("func_name"));
	m.def("dispatch_papyrus_static_ex", &SPF::Papyrus::PapyrusBridge::DispatchStaticCallEx,
		py::arg("script_name"), py::arg("func_name"), py::arg("args_json") = "[]", py::arg("call_id") = "");
	m.def("dispatch_papyrus_method", &SPF::Papyrus::PapyrusBridge::DispatchMethodCall,
		py::arg("form_id"), py::arg("script_name"), py::arg("func_name"), py::arg("args_json") = "[]", py::arg("call_id") = "");
	m.def("dispatch_papyrus_method_handle", &SPF::Papyrus::PapyrusBridge::DispatchMethodCallByHandle,
		py::arg("vm_handle"), py::arg("script_name"), py::arg("func_name"), py::arg("args_json") = "[]", py::arg("call_id") = "");
	m.def("get_papyrus_property", [](
		std::uint32_t      a_formId,
		std::uint64_t      a_vmHandle,
		const std::string& a_scriptName,
		const std::string& a_propName) -> py::object {
		std::optional<std::string> res;
		{
			SPF::Runtime::WorkerRelease release;
			res = SPF::Papyrus::PapyrusBridge::GetPropertyJson(
				a_formId, static_cast<RE::VMHandle>(a_vmHandle), a_scriptName, a_propName);
		}
		return res ? py::object(py::str(*res)) : py::none();
	}, py::arg("form_id") = 0, py::arg("vm_handle") = 0, py::arg("script_name") = "", py::arg("prop_name") = "");
	m.def("set_papyrus_property", [](
		std::uint32_t      a_formId,
		std::uint64_t      a_vmHandle,
		const std::string& a_scriptName,
		const std::string& a_propName,
		const std::string& a_valueJson) {
		return SPF::Papyrus::PapyrusBridge::SetPropertyJson(
			a_formId, static_cast<RE::VMHandle>(a_vmHandle), a_scriptName, a_propName, a_valueJson);
	}, py::arg("form_id") = 0, py::arg("vm_handle") = 0, py::arg("script_name") = "", py::arg("prop_name") = "", py::arg("value_json") = "null");
	m.def("send_mod_event", &SPF::Papyrus::PapyrusBridge::SendModEvent,
		py::arg("event_name"), py::arg("str_arg") = "", py::arg("num_arg") = 0.0f, py::arg("sender_form_id") = 0);
	m.def("papyrus_push_chunk", &SPF::Papyrus::PapyrusBridge::PushMailboxChunk,
		py::arg("channel"), py::arg("chunk"));
	m.def("papyrus_get_chunks", &SPF::Papyrus::PapyrusBridge::GetMailboxChunks,
		py::arg("channel"));
	m.def("papyrus_clear_chunks", &SPF::Papyrus::PapyrusBridge::ClearMailboxChunks,
		py::arg("channel"));
	m.def("describe_papyrus_script", [](const std::string& a_className) -> py::object {
		std::optional<std::string> res;
		{
			SPF::Runtime::WorkerRelease release;
			res = SPF::Papyrus::PapyrusBridge::DescribeScriptJson(a_className);
		}
		return (res && *res != "null") ? py::object(py::str(*res)) : py::none();
	}, py::arg("class_name"));
	m.def("list_papyrus_scripts", []() {
		std::vector<std::string> res;
		{
			SPF::Runtime::WorkerRelease release;
			res = SPF::Papyrus::PapyrusBridge::ListLoadedScripts();
		}
		return res;
	});

	// Third-party SKSE Plugin SDK Registry
	m.def("list_native_plugins", []() {
		const auto plugins = SPF::Runtime::PluginRegistry::GetSingleton()->ListPlugins();
		py::list out;
		for (const auto& p : plugins) {
			py::dict pd;
			pd["id"] = p.id;
			pd["version"] = p.version;
			py::list cmds;
			for (const auto& c : p.commands) {
				py::dict cd;
				cd["name"] = c.name;
				cd["doc"] = c.doc;
				cd["signature_json"] = c.signatureJson;
				cmds.append(std::move(cd));
			}
			pd["commands"] = std::move(cmds);
			out.append(std::move(pd));
		}
		return out;
	});

	m.def("invoke_native_plugin_command", [](const std::string& a_plugin, const std::string& a_cmd, const std::string& a_argsJson) {
		SPF::Runtime::WorkerRelease release;
		return SPF::Runtime::PluginRegistry::GetSingleton()->InvokeCommand(a_plugin, a_cmd, a_argsJson);
	}, py::arg("plugin_id"), py::arg("command_name"), py::arg("args_json") = "{}");

	m.def("probe_optional_skyrim_plugins", []() {
		const auto probes = SPF::Runtime::PluginRegistry::GetSingleton()->ProbeOptionalSkyrimPlugins();
		py::list out;
		for (const auto& pr : probes) {
			py::dict d;
			d["name"] = pr.name;
			d["dll_name"] = pr.dllName;
			d["loaded"] = pr.loaded;
			out.append(std::move(d));
		}
		return out;
	});

	// Persistence storage engine
	m.def("storage_get_json", [](const std::string& a_scope, const std::string& a_key) -> py::object {
		const auto val = SPF::Persistence::StorageEngine::GetSingleton()->GetJson(a_scope, a_key);
		if (!val) {
			return py::none();
		}
		return py::str(val->dump());
	}, py::arg("scope"), py::arg("key"));

	m.def("storage_set_json", [](const std::string& a_scope, const std::string& a_key, const std::string& a_jsonStr) {
		try {
			auto parsed = nlohmann::json::parse(a_jsonStr);
			SPF::Persistence::StorageEngine::GetSingleton()->SetJson(a_scope, a_key, std::move(parsed));
			return true;
		} catch (const std::exception& e) {
			logger::warn("storage_set_json parse error for '{}:{}': {}", a_scope, a_key, e.what());
			return false;
		}
	}, py::arg("scope"), py::arg("key"), py::arg("json_value"));

	m.def("storage_delete", [](const std::string& a_scope, const std::string& a_key) {
		return SPF::Persistence::StorageEngine::GetSingleton()->DeleteKey(a_scope, a_key);
	}, py::arg("scope"), py::arg("key"));

	m.def("storage_list_keys", [](const std::string& a_scope) {
		return SPF::Persistence::StorageEngine::GetSingleton()->ListKeys(a_scope);
	}, py::arg("scope"));

	m.def("storage_save_global", []() {
		return SPF::Persistence::StorageEngine::GetSingleton()->SaveGlobalToDisk();
	});

	// Synthetic event emission & framework control
	m.def("emit_synthetic_event", [](const std::string& a_name, const std::string& a_source, const std::string& a_payloadJson) {
		nlohmann::json payload = nlohmann::json::object();
		if (!a_payloadJson.empty()) {
			try {
				payload = nlohmann::json::parse(a_payloadJson);
			} catch (...) {
				payload = nlohmann::json{ { "raw", a_payloadJson } };
			}
		}
		SPF::Engine::EventBridge::GetSingleton()->EmitSyntheticEvent(a_name, a_source, std::move(payload));
	}, py::arg("name"), py::arg("source") = "synthetic", py::arg("payload_json") = "{}");

	m.def("request_reload_all", []() {
		SPF::Runtime::PythonRuntime::GetSingleton()->RequestReloadAll();
	});

	m.def("register_hotkey", [](std::uint32_t a_vk, bool a_shift, bool a_ctrl, bool a_alt, const std::string& a_owner) {
		SPF::UI::ControlCenter::GetSingleton()->RegisterHotkey(a_vk, a_shift, a_ctrl, a_alt, a_owner);
	}, py::arg("vk"), py::arg("shift") = false, py::arg("ctrl") = false, py::arg("alt") = false, py::arg("owner") = "");

	m.def("clear_hotkeys_for_owner", [](const std::string& a_owner) {
		return SPF::UI::ControlCenter::GetSingleton()->ClearHotkeysForOwner(a_owner);
	}, py::arg("owner"));

	m.def("clear_registered_hotkeys", []() {
		SPF::UI::ControlCenter::GetSingleton()->ClearRegisteredHotkeys();
	});

	m.def("list_registered_hotkeys", []() {
		const auto hotkeys = SPF::UI::ControlCenter::GetSingleton()->ListRegisteredHotkeys();
		py::list out;
		for (const auto& hk : hotkeys) {
			py::dict d;
			d["combo"] = SPF::UI::ControlCenter::FormatHotkeyCombo(hk.vk, hk.shift, hk.ctrl, hk.alt);
			d["vk"] = hk.vk;
			d["shift"] = hk.shift;
			d["ctrl"] = hk.ctrl;
			d["alt"] = hk.alt;
			d["owner"] = hk.owner;
			out.append(std::move(d));
		}
		return out;
	});

	m.def("return_python_call", [](const std::string& a_callId, bool a_ok, const std::string& a_resultJson) {
		return SPF::Papyrus::PythonCall::Complete(a_callId, a_ok, a_resultJson);
	}, py::arg("call_id"), py::arg("ok"), py::arg("result_json"));
	m.def("get_form_journal", []() { return SPF::Engine::FormJournal::GetSingleton()->JournalJson(); });

	// Script watchdog (see Runtime/ScriptWatchdog.h)
	m.def("watchdog_configure", [](py::object a_excType, std::uint32_t a_timeoutMs) {
		SPF::Runtime::ScriptWatchdog::GetSingleton()->Configure(a_excType.ptr(), a_timeoutMs);
		SPF::Runtime::ScriptWatchdog::GetSingleton()->Start();
	}, py::arg("exc_type"), py::arg("timeout_ms"));
	m.def("watchdog_enter", []() { SPF::Runtime::ScriptWatchdog::GetSingleton()->Enter(); });
	m.def("watchdog_exit", []() { SPF::Runtime::ScriptWatchdog::GetSingleton()->Exit(); });
	// Enter/call/Exit with no Python bytecode between the callee returning and Exit(): a timeout
	// fired just as the callee finished can never surface in framework code afterwards.
	m.def("watchdog_call", [](py::object a_fn) -> py::object {
		auto* wd = SPF::Runtime::ScriptWatchdog::GetSingleton();
		wd->Enter();
		try {
			py::object r = a_fn();
			wd->Exit();
			return r;
		} catch (...) {
			wd->Exit();
			throw;
		}
	}, py::arg("fn"));
	m.def("watchdog_fired_count", []() { return SPF::Runtime::ScriptWatchdog::GetSingleton()->FiredCount(); });

	m.def("set_subscribed_events", [](const std::vector<std::string>& a_names) {
		SPF::Engine::EventBridge::GetSingleton()->SetSubscribedEvents(a_names);
	}, py::arg("event_names"));

	// Declarative ImGui HUD / MCM / Standalone Windows
	m.def("ui_upsert_surface", [](const std::string& a_specJson) {
		std::string err;
		if (!SPF::UI::CustomUiManager::GetSingleton()->UpsertSurfaceFromJson(a_specJson, &err)) {
			if (!err.empty()) {
				logger::warn("[UI] ui_upsert_surface failed: {}", err);
			}
			return false;
		}
		return true;
	}, py::arg("spec_json"));

	m.def("ui_remove_surface", [](const std::string& a_id) {
		return SPF::UI::CustomUiManager::GetSingleton()->RemoveSurface(a_id);
	}, py::arg("surface_id"));

	m.def("ui_set_surface_visible", [](const std::string& a_id, bool a_visible) {
		return SPF::UI::CustomUiManager::GetSingleton()->SetSurfaceVisible(a_id, a_visible);
	}, py::arg("surface_id"), py::arg("visible") = true);

	m.def("ui_clear_owner", [](const std::string& a_owner) {
		return SPF::UI::CustomUiManager::GetSingleton()->ClearOwner(a_owner);
	}, py::arg("owner"));

	m.def("ui_clear_all", []() {
		SPF::UI::CustomUiManager::GetSingleton()->ClearAll();
	});

	m.def("ui_list_surfaces", []() {
		const auto items = SPF::UI::CustomUiManager::GetSingleton()->ListSurfaceSummaries();
		py::list   out;
		for (const auto& item : items) {
			py::dict d;
			d["id"] = item.value("id", "");
			d["title"] = item.value("title", "");
			d["owner"] = item.value("owner", "");
			d["kind"] = item.value("kind", "hud");
			d["visible"] = item.value("visible", true);
			d["widget_count"] = item.value("widget_count", 0);
			out.append(std::move(d));
		}
		return out;
	});

	// ------------------------------------------------------------------------------------------
	// Batched reads: N queries -> ONE game-thread task (one frame wait instead of N).
	// Each op is parsed under the GIL, executed on the game thread (GameApi's nested
	// RunSyncQuery runs inline there), and converted back to Python under the GIL.
	// ------------------------------------------------------------------------------------------
	{
		using Converter = std::function<py::object()>;
		using GtOp = std::function<Converter()>;
		using Builder = std::function<GtOp(const py::tuple&)>;
		namespace GA = SPF::Engine;

		const auto u32 = [](const py::tuple& a, std::size_t i, std::uint32_t d = 0) {
			return a.size() > i ? a[i].cast<std::uint32_t>() : d;
		};
		const auto str = [](const py::tuple& a, std::size_t i) {
			return a.size() > i ? a[i].cast<std::string>() : std::string{};
		};
		const auto prim = [](auto a_opt) -> Converter {
			return [v = std::move(a_opt)]() -> py::object { return v ? py::cast(*v) : py::none(); };
		};

		auto builders = std::make_shared<std::unordered_map<std::string, Builder>>();
		auto& b = *builders;
		b["get_player"] = [](const py::tuple&) -> GtOp {
			return [] {
				auto s = GA::GameApi::GetPlayerSnapshot();
				return Converter([s] { return (s && s->formId != 0) ? py::object(ActorSnapshotToDict(*s)) : py::none(); });
			};
		};
		b["get_actor"] = [u32](const py::tuple& a) -> GtOp {
			return [id = u32(a, 0, 0x14)] {
				auto s = GA::GameApi::GetActorSnapshot(id);
				return Converter([s] { return (s && s->formId != 0) ? py::object(ActorSnapshotToDict(*s)) : py::none(); });
			};
		};
		b["get_actor_extended"] = [u32](const py::tuple& a) -> GtOp {
			return [id = u32(a, 0, 0x14)] {
				auto s = GA::GameApi::GetActorExtendedSnapshot(id);
				return Converter([s] { return (s && s->valid) ? py::object(ActorExtendedToDict(*s)) : py::none(); });
			};
		};
		b["get_actor_value"] = [u32, str](const py::tuple& a) -> GtOp {
			return [id = u32(a, 0), av = str(a, 1)] {
				auto s = GA::GameApi::GetActorValue(id, av);
				return Converter([s] { return (s && s->valid) ? py::object(ActorValueToDict(*s)) : py::none(); });
			};
		};
		b["lookup_form"] = [u32](const py::tuple& a) -> GtOp {
			return [id = u32(a, 0)] {
				auto s = GA::GameApi::LookupForm(id);
				return Converter([s] { return (s && s->valid) ? py::object(FormSnapshotToDict(*s)) : py::none(); });
			};
		};
		b["lookup_form_by_editor_id"] = [str](const py::tuple& a) -> GtOp {
			return [e = str(a, 0)] {
				auto s = GA::GameApi::LookupFormByEditorId(e);
				return Converter([s] { return (s && s->valid) ? py::object(FormSnapshotToDict(*s)) : py::none(); });
			};
		};
		b["lookup_form_by_mod_and_id"] = [str, u32](const py::tuple& a) -> GtOp {
			return [p = str(a, 0), id = u32(a, 1)] {
				auto s = GA::GameApi::LookupFormByModAndId(p, id);
				return Converter([s] { return (s && s->valid) ? py::object(FormSnapshotToDict(*s)) : py::none(); });
			};
		};
		b["get_world"] = [](const py::tuple&) -> GtOp {
			return [] {
				auto s = GA::GameApi::GetWorldSnapshot();
				return Converter([s] { return (s && s->valid) ? py::object(WorldSnapshotToDict(*s)) : py::none(); });
			};
		};
		b["get_crosshair_ref"] = [](const py::tuple&) -> GtOp {
			return [] {
				auto s = GA::GameApi::GetCrosshairRef();
				return Converter([s] { return (s && s->formId != 0) ? py::object(NearbyRefToDict(*s)) : py::none(); });
			};
		};
		b["get_references_in_range"] = [u32](const py::tuple& a) -> GtOp {
			const float       radius = a.size() > 1 ? a[1].cast<float>() : 1024.0f;
			const std::size_t maxN = a.size() > 2 ? a[2].cast<std::size_t>() : 64;
			const bool        actorsOnly = a.size() > 3 ? a[3].cast<bool>() : false;
			std::vector<std::uint8_t> types;
			if (a.size() > 4 && !a[4].is_none()) {
				for (const auto& type : a[4]) types.push_back(type.cast<std::uint8_t>());
			}
			const bool includeDisabled = a.size() > 5 ? a[5].cast<bool>() : false;
			return [id = u32(a, 0, 0x14), radius, maxN, actorsOnly, types = std::move(types), includeDisabled] {
				auto s = GA::GameApi::GetReferencesInRange(id, radius, maxN, actorsOnly, types, includeDisabled);
				return Converter([s] { return s ? py::object(NearbyRefsToList(*s)) : py::none(); });
			};
		};
		b["get_inventory"] = [u32](const py::tuple& a) -> GtOp {
			const std::size_t limit = a.size() > 1 ? a[1].cast<std::size_t>() : 256;
			return [id = u32(a, 0, 0x14), limit] {
				auto s = GA::GameApi::GetInventory(id, limit);
				return Converter([s] { return s ? py::object(InventoryToList(*s)) : py::none(); });
			};
		};
		b["get_quest"] = [u32](const py::tuple& a) -> GtOp {
			return [id = u32(a, 0)] {
				auto s = GA::GameApi::GetQuestSnapshot(id);
				return Converter([s] { return (s && s->valid) ? py::object(QuestSnapshotToDict(*s)) : py::none(); });
			};
		};
		b["get_ref_details"] = [u32](const py::tuple& a) -> GtOp {
			return [id = u32(a, 0)] { return SPF::Runtime::BatchRefDetails(id); };
		};
		b["get_npc_ai_state"] = [u32](const py::tuple& a) -> GtOp {
			return [id = u32(a, 0)] { return SPF::Runtime::BatchAiState(id); };
		};
		b["get_form_details"] = [u32](const py::tuple& a) -> GtOp {
			return [id = u32(a, 0)] {
				auto s = GA::GameApi::GetFormDetails(id);
				return Converter([s] { return (s && s->valid) ? py::object(FormDetailsToDict(*s)) : py::none(); });
			};
		};
		// Primitive-result reads.
		b["has_perk"] = [u32, prim](const py::tuple& a) -> GtOp { return [=, x = u32(a, 0), y = u32(a, 1)] { return prim(GA::GameApi::HasPerk(x, y)); }; };
		b["has_spell"] = [u32, prim](const py::tuple& a) -> GtOp { return [=, x = u32(a, 0), y = u32(a, 1)] { return prim(GA::GameApi::HasSpell(x, y)); }; };
		b["has_keyword"] = [u32, str, prim](const py::tuple& a) -> GtOp { return [=, x = u32(a, 0), k = str(a, 1)] { return prim(GA::GameApi::HasKeyword(x, k)); }; };
		b["get_detection_level"] = [u32, prim](const py::tuple& a) -> GtOp { return [=, x = u32(a, 0), y = u32(a, 1)] { return prim(GA::GameApi::GetDetectionLevel(x, y)); }; };
		b["get_graph_var_float"] = [u32, str, prim](const py::tuple& a) -> GtOp { return [=, x = u32(a, 0), k = str(a, 1)] { return prim(GA::GameApi::GetGraphVariableFloat(x, k)); }; };
		b["get_graph_var_int"] = [u32, str, prim](const py::tuple& a) -> GtOp { return [=, x = u32(a, 0), k = str(a, 1)] { return prim(GA::GameApi::GetGraphVariableInt(x, k)); }; };
		b["get_graph_var_bool"] = [u32, str, prim](const py::tuple& a) -> GtOp { return [=, x = u32(a, 0), k = str(a, 1)] { return prim(GA::GameApi::GetGraphVariableBool(x, k)); }; };
		b["get_global_value"] = [u32, prim](const py::tuple& a) -> GtOp { return [=, x = u32(a, 0)] { return prim(GA::GameApi::GetGlobalValue(x)); }; };
		b["get_faction_rank"] = [u32, prim](const py::tuple& a) -> GtOp { return [=, x = u32(a, 0), y = u32(a, 1)] { return prim(GA::GameApi::GetFactionRank(x, y)); }; };
		b["is_quest_stage_done"] = [u32, prim](const py::tuple& a) -> GtOp {
			return [=, x = u32(a, 0), st = static_cast<std::uint16_t>(u32(a, 1))] { return prim(GA::GameApi::IsQuestStageDone(x, st)); };
		};
		b["has_line_of_sight"] = [u32, prim](const py::tuple& a) -> GtOp { return [=, x = u32(a, 0), y = u32(a, 1, 0x14)] { return prim(GA::GameApi::HasLineOfSight(x, y)); }; };
		b["is_hostile_to_actor"] = [u32, prim](const py::tuple& a) -> GtOp { return [=, x = u32(a, 0), y = u32(a, 1, 0x14)] { return prim(GA::GameApi::IsHostileToActor(x, y)); }; };
		b["get_relationship_rank"] = [u32, prim](const py::tuple& a) -> GtOp { return [=, x = u32(a, 0), y = u32(a, 1, 0x14)] { return prim(GA::GameApi::GetRelationshipRank(x, y)); }; };
		b["get_faction_reaction"] = [u32, prim](const py::tuple& a) -> GtOp { return [=, x = u32(a, 0), y = u32(a, 1, 0x14)] { return prim(GA::GameApi::GetFactionReaction(x, y)); }; };
		b["get_distance"] = [u32, prim](const py::tuple& a) -> GtOp { return [=, x = u32(a, 0), y = u32(a, 1, 0x14)] { return prim(GA::GameApi::GetDistance(x, y)); }; };
		b["get_heading_angle"] = [u32, prim](const py::tuple& a) -> GtOp {
			const bool absA = a.size() > 2 ? a[2].cast<bool>() : false;
			return [=, x = u32(a, 0), y = u32(a, 1, 0x14)] { return prim(GA::GameApi::GetHeadingAngle(x, y, absA)); };
		};
		b["has_magic_effect_with_keyword"] = [u32, str, prim](const py::tuple& a) -> GtOp {
			return [=, x = u32(a, 0), k = str(a, 1)] { return prim(GA::GameApi::HasMagicEffectWithKeyword(x, k)); };
		};
		b["form_list_has_form"] = [u32, prim](const py::tuple& a) -> GtOp { return [=, x = u32(a, 0), y = u32(a, 1)] { return prim(GA::GameApi::FormListHasForm(x, y)); }; };

		m.def("batch_read_ops", [builders]() {
			std::vector<std::string> names;
			for (const auto& [k, v] : *builders) names.push_back(k);
			std::ranges::sort(names);
			return names;
		});

		m.def("run_read_batch", [builders](const py::list& a_ops) -> py::list {
			// 1) Parse under the GIL.
			std::vector<GtOp> ops;
			ops.reserve(a_ops.size());
			for (const auto& item : a_ops) {
				const auto tup = py::reinterpret_borrow<py::sequence>(item);
				if (tup.size() == 0) throw py::value_error("batch op must be (name, *args)");
				const auto name = tup[0].cast<std::string>();
				const auto it = builders->find(name);
				if (it == builders->end()) throw py::value_error("unsupported batch read op: " + name);
				py::tuple args(tup.size() - 1);
				for (std::size_t i = 1; i < tup.size(); ++i) args[i - 1] = tup[i];
				ops.push_back(it->second(args));
			}
			// 2) Execute in game-thread tasks of at most kChunk ops, so a huge batch cannot blow
			//    the frame budget in one go (each chunk is one round trip).
			constexpr std::size_t kChunk = 256;
			py::list              out;
			for (std::size_t base = 0; base < ops.size(); base += kChunk) {
				const std::size_t      count = std::min(kChunk, ops.size() - base);
				std::vector<GtOp>      chunk(std::make_move_iterator(ops.begin() + base),
						 std::make_move_iterator(ops.begin() + base + count));
				std::optional<std::vector<Converter>> results;
				{
					SPF::Runtime::WorkerRelease release;
					results = SPF::Engine::GameThreadDispatcher::GetSingleton()->RunSyncQuery<std::vector<Converter>>(
						"ReadBatch",
						[chunk = std::move(chunk)]() {
							std::vector<Converter> res;
							res.reserve(chunk.size());
							for (const auto& op : chunk) {
								try {
									res.push_back(op());
								} catch (...) {
									res.push_back(Converter([] { return py::none(); }));
								}
							}
							return res;
						});
				}
				// 3) Convert under the GIL.
				if (!results) {
					for (std::size_t i = 0; i < count; ++i) out.append(py::none());
					continue;
				}
				for (auto& conv : *results) out.append(conv ? conv() : py::none());
			}
			return out;
		}, py::arg("ops"));
	}

	SPF::Runtime::RegisterGameApiV5Bindings(m);
}

namespace SPF::Runtime
{
	py::dict Vec3ToPyDict(const SPF::Engine::Vec3& a_v)
	{
		return Vec3ToDict(a_v);
	}

	py::dict FormSnapshotToPyDict(const SPF::Engine::FormSnapshot& a_form)
	{
		return FormSnapshotToDict(a_form);
	}

	bool RegisterNativeEmbeddedModule()
	{
		return PyImport_AppendInittab("_spf_native", &PyInit__spf_native) == 0;
	}
}
