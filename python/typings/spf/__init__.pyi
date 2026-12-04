from __future__ import annotations

from spf import (
    api,
    behaviors,
    events,
    mechanics,
    plugins,
    storage,
    tasks,
    timers,
    types,
    ui,
)

__version__: str

PLAYER_FORM_ID = types.PLAYER_FORM_ID
ActiveEffectSnapshot = types.ActiveEffectSnapshot
ActorExtendedSnapshot = types.ActorExtendedSnapshot
ActorSnapshot = types.ActorSnapshot
ActorValueSnapshot = types.ActorValueSnapshot
DamageRule = types.DamageRule
DiagnosticEntry = types.DiagnosticEntry
EventContext = types.EventContext
FactionRank = types.FactionRank
FormDetailsSnapshot = types.FormDetailsSnapshot
FormSnapshot = types.FormSnapshot
HotkeyBindingInfo = types.HotkeyBindingInfo
InventoryItem = types.InventoryItem
ModuleManifest = types.ModuleManifest
NativeCommandSpec = types.NativeCommandSpec
NativePluginSpec = types.NativePluginSpec
NearbyRefSnapshot = types.NearbyRefSnapshot
OptionalPluginStatus = types.OptionalPluginStatus
PapyrusFuture = types.PapyrusFuture
PerfSnapshot = types.PerfSnapshot
QuestAliasSnapshot = types.QuestAliasSnapshot
QuestObjectiveSnapshot = types.QuestObjectiveSnapshot
QuestSnapshot = types.QuestSnapshot
Vec3 = types.Vec3
WorldSnapshot = types.WorldSnapshot

EventBus = events.EventBus
bus = events.bus
off = events.off
on = events.on
on_hotkey = events.on_hotkey
on_mod_event = events.on_mod_event
resolve_key_vk = events.resolve_key_vk

TimerScheduler = timers.TimerScheduler
after = timers.after
cancel_timer = timers.cancel_timer
every = timers.every
scheduler = timers.scheduler

AsyncTask = tasks.AsyncTask
TaskRunner = tasks.TaskRunner
async_task = tasks.async_task
sleep = tasks.sleep
spawn_task = tasks.spawn_task
task_runner = tasks.task_runner
wait_for_event = tasks.wait_for_event

BehaviorManager = behaviors.BehaviorManager
BehaviorState = behaviors.BehaviorState
FormBehavior = behaviors.FormBehavior
behavior_manager = behaviors.behavior_manager
bind_behavior = behaviors.bind_behavior

HudPanel = ui.HudPanel
McmPage = ui.McmPage
UiManager = ui.UiManager
UiSurface = ui.UiSurface
UiWindow = ui.UiWindow
on_ui_action = ui.on_ui_action
ui_manager = ui.ui_manager

ScopedStorage = storage.ScopedStorage
get_global_storage = storage.get_global_storage
get_save_storage = storage.get_save_storage

Mechanic = mechanics.Mechanic
MechanicRegistry = mechanics.MechanicRegistry
StackCounter = mechanics.StackCounter
StateMachine = mechanics.StateMachine
mechanic = mechanics.mechanic
register_mechanic = mechanics.register_mechanic
registry = mechanics.registry

generate_plugin_stubs = plugins.generate_plugin_stubs
invoke_plugin_command = plugins.invoke_plugin_command
list_native_plugins = plugins.list_native_plugins
probe_optional_skyrim_plugins = plugins.probe_optional_skyrim_plugins

add_damage_rule = api.add_damage_rule
add_item = api.add_item
add_keyword_to_form = api.add_keyword_to_form
add_spell = api.add_spell
call_papyrus_chunked = api.call_papyrus_chunked
call_papyrus_handle_method = api.call_papyrus_handle_method
call_papyrus_method = api.call_papyrus_method
call_papyrus_static = api.call_papyrus_static
cast_spell = api.cast_spell
clear_damage_rules = api.clear_damage_rules
clone_form = api.clone_form
damage_actor_value = api.damage_actor_value
delete_reference = api.delete_reference
dispatch_papyrus_static = api.dispatch_papyrus_static
dispel_spell = api.dispel_spell
edit_armor = api.edit_armor
edit_spell = api.edit_spell
edit_weapon = api.edit_weapon
emit_event = api.emit_event
equip_item = api.equip_item
equip_shout = api.equip_shout
equip_spell = api.equip_spell
evaluate_package = api.evaluate_package
force_ref_into_alias = api.force_ref_into_alias
force_weather = api.force_weather
generate_papyrus_bridge_script = api.generate_papyrus_bridge_script
get_actor = api.get_actor
get_actor_extended = api.get_actor_extended
get_actor_value = api.get_actor_value
get_config = api.get_config
get_crosshair_ref = api.get_crosshair_ref
get_detection_level = api.get_detection_level
get_dialogue_speaker = api.get_dialogue_speaker
get_faction_rank = api.get_faction_rank
get_form_details = api.get_form_details
get_global_value = api.get_global_value
get_graph_var_bool = api.get_graph_var_bool
get_graph_var_float = api.get_graph_var_float
get_graph_var_int = api.get_graph_var_int
get_inventory = api.get_inventory
get_papyrus_property = api.get_papyrus_property
get_paths = api.get_paths
get_perf_snapshot = api.get_perf_snapshot
get_player = api.get_player
get_quest = api.get_quest
get_quest_alias_ref = api.get_quest_alias_ref
get_recent_diagnostics = api.get_recent_diagnostics
get_references_in_range = api.get_references_in_range
get_session_info = api.get_session_info
get_world = api.get_world
has_keyword = api.has_keyword
has_perk = api.has_perk
has_spell = api.has_spell
is_game_paused = api.is_game_paused
is_in_dialogue_with_player = api.is_in_dialogue_with_player
is_quest_stage_done = api.is_quest_stage_done
list_damage_rules = api.list_damage_rules
list_registered_hotkeys = api.list_registered_hotkeys
log_debug = api.log_debug
log_error = api.log_error
log_info = api.log_info
log_warn = api.log_warn
lookup_form = api.lookup_form
lookup_form_by_editor_id = api.lookup_form_by_editor_id
lookup_form_by_mod_and_id = api.lookup_form_by_mod_and_id
mod_actor_value = api.mod_actor_value
move_to = api.move_to
papyrus_array = api.papyrus_array
papyrus_form = api.papyrus_form
papyrus_handle = api.papyrus_handle
papyrus_mailbox_read_json = api.papyrus_mailbox_read_json
papyrus_mailbox_write_json = api.papyrus_mailbox_write_json
papyrus_split_chunks = api.papyrus_split_chunks
place_at_me = api.place_at_me
print_console = api.print_console
release_weather_override = api.release_weather_override
remove_damage_rule = api.remove_damage_rule
remove_from_faction = api.remove_from_faction
remove_item = api.remove_item
remove_keyword_from_form = api.remove_keyword_from_form
remove_spell = api.remove_spell
request_reload_all = api.request_reload_all
reset_quest = api.reset_quest
resolve_stable_key = api.resolve_stable_key
restore_actor_value = api.restore_actor_value
send_animation_event = api.send_animation_event
send_mod_event = api.send_mod_event
set_activation_blocked = api.set_activation_blocked
set_angle = api.set_angle
set_disabled = api.set_disabled
set_essential = api.set_essential
set_faction_rank = api.set_faction_rank
set_form_name = api.set_form_name
set_form_value = api.set_form_value
set_form_weight = api.set_form_weight
set_game_hour = api.set_game_hour
set_global_value = api.set_global_value
set_graph_var_bool = api.set_graph_var_bool
set_graph_var_float = api.set_graph_var_float
set_graph_var_int = api.set_graph_var_int
set_papyrus_property = api.set_papyrus_property
set_position = api.set_position
set_protected = api.set_protected
set_quest_objective_completed = api.set_quest_objective_completed
set_quest_objective_displayed = api.set_quest_objective_displayed
set_quest_objective_failed = api.set_quest_objective_failed
set_quest_stage = api.set_quest_stage
set_scale = api.set_scale
show_notification = api.show_notification
start_combat = api.start_combat
start_quest = api.start_quest
stop_combat = api.stop_combat
stop_quest = api.stop_quest
stop_translation = api.stop_translation
translate_to = api.translate_to
unequip_item = api.unequip_item
