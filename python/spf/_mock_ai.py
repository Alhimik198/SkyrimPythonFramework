"""In-memory mock implementations for SPF GameApi v5 AI, faction, crime, and ref operations."""

from __future__ import annotations

from typing import Any


class InMemoryAiMixin:
    """Mixin extending `InMemoryBackend` with GameApi v5 offline queries and mutations."""

    mutations: list[tuple[str, tuple[Any, ...]]]
    actors: dict[int, dict[str, Any]]
    actors_extended: dict[int, dict[str, Any]]
    player: dict[str, Any] | None
    forms: dict[int, dict[str, Any]]
    quest_alias_refs: dict[tuple[int, int | str], dict[str, Any]]

    def _init_ai_mock_state(self) -> None:
        self.refused_animations: set[str | int] = set()
        self.npc_controls: dict[int, dict[int, str]] = {}  # actor -> {facet bit: owner}
        self.npc_package_lists: dict[int, list[int]] = {}
        self.npc_package_originals: dict[int, list[int]] = {}
        self.npc_ai_states: dict[int, dict[str, Any]] = {}
        self.line_of_sight: dict[tuple[int, int], bool] = {}
        self.active_clips: dict[int, list[dict[str, Any]]] = {}
        self.node_positions: dict[int, dict[str, dict[str, float]]] = {}
        self.recent_sounds: list[dict[str, Any]] = []
        self.nav_path: dict[str, Any] | None = None  # None = a straight way
        self.navmesh: list[float] = []
        self.held_look = 0
        self.own_move_ago = -1.0
        self.agent_state = "{}"
        self.player_lines: list[tuple[str, bool]] = []
        self.module_texts = "{}"
        self.control_center = (False, "")
        self.menu_language = "en"
        self.ray_hit: dict[str, Any] = {}  # laid over a free way
        self.overlaps: list[dict[str, Any]] | None = []  # what find_overlaps finds
        self.marks: list[dict[str, Any]] = []
        self.measured: dict[int, tuple[float, ...]] = {}  # boxes from the vertices
        self.shapes: dict[int, tuple[Any, Any]] = {}  # upper third, places
        self.placeable: list[tuple[Any, ...]] | None = []  # rows of the catalog
        self.hostility: dict[tuple[int, int], bool] = {}
        self.ui_state: dict[str, Any] = {
            "paused": False,
            "menus": [],
            "message": None,
            "buttons": [],
            "talking_to": 0,
            "speaking": False,
            "topics": [],
            "subtitles": [],
        }
        self.menu_items: dict[str, list[dict[str, Any]]] = {}
        self.relations: dict[int, list[dict[str, Any]]] = {}
        self.vendors: dict[int, dict[str, Any]] = {}
        self.vendor_refuses: set[tuple[int, int]] = set()
        self.settings: dict[str, Any] = {}
        self.stolen_items: dict[int, list[dict[str, Any]]] = {}
        self.windows_voices = [
            ("mark", "Microsoft Mark", "en-US", False),
            ("david", "Microsoft David", "en-US", True),
            ("irina", "Microsoft Irina", "ru-RU", False),
        ]
        self.speech_lines, self.speech_now = 0, 1  # 0: speaks, 1: is over, 2: failed
        self.menu_values: dict[str, Any] = {}
        self.relationship_ranks: dict[tuple[int, int], int] = {}
        self.faction_reactions: dict[tuple[int, int], int] = {}
        self.heading_angles: dict[tuple[int, int], float] = {}
        self.distances: dict[tuple[int, int], float] = {}
        self.mgef_keywords: set[tuple[int, str]] = set()
        self.ref_details: dict[int, dict[str, Any]] = {}
        self.origins: dict[int, dict[str, Any]] = {}
        self.links: dict[int, dict[str, Any]] = {}
        self.sources: dict[str, Any] = {"lights": [], "sounds": []}
        self.navmesh_facts: dict[str, Any] = {}
        self.form_lists: dict[int, list[dict[str, Any]]] = {}
        self.crime_gold: dict[int, dict[str, Any]] = {}
        self.player_extra: dict[str, Any] = {
            "valid": True,
            "is_god_mode": False,
            "is_grabbing": False,
            "grabbed_ref_form_id": 0,
            "command_actor_form_id": 0,
        }

    def _record_ai(self, name: str, *args: Any) -> bool:
        self.mutations.append((name, args))
        return True

    def _actor_dict(self, actor_id: int) -> dict[str, Any] | None:
        if actor_id == 0x14 and self.player is not None:
            return self.player
        return self.actors.get(actor_id)

    def has_line_of_sight(self, observer_id: int, target_id: int) -> bool | None:
        if observer_id == 0 or target_id == 0:
            return None
        return bool(self.line_of_sight.get((int(observer_id), int(target_id)), True))

    def get_active_clips(self, actor_id: int) -> list[dict[str, Any]] | None:
        clips = self.active_clips.get(int(actor_id))
        return None if clips is None else [dict(c) for c in clips]

    def get_node_positions(self, ref_id: int, names: list[str]) -> dict[str, Any] | None:
        nodes = self.node_positions.get(int(ref_id))
        return None if nodes is None else {n: dict(nodes[n]) for n in names if n in nodes}

    def get_recent_sounds(self, seconds: float, radius: float) -> list[dict[str, Any]] | None:
        return [
            dict(s)
            for s in self.recent_sounds
            if (s["is_playing"] or s["age"] <= seconds) and (radius <= 0 or s["distance"] <= radius)
        ]

    def find_path(self, start: list[float], goal: list[float]) -> dict[str, Any] | None:
        ends = [dict(zip("xyz", p, strict=True)) for p in (start, goal)]
        return dict(self.nav_path or {"reachable": True, "note": "", "points": ends})

    def get_navmesh(self, center: list[float], radius: float) -> list[float] | None:
        return list(self.navmesh)

    def get_origin(self, form_id: int) -> dict[str, Any] | None:
        return self.origins.get(int(form_id))

    def get_links(self, ref_id: int) -> dict[str, Any] | None:
        return self.links.get(int(ref_id))

    def get_sources(self, center: list[float], radius: float) -> dict[str, Any] | None:
        return self.sources

    def list_placeable(self) -> list[tuple[Any, ...]] | None:
        return self.placeable

    def measure_model(self, form_id: int) -> tuple[Any, ...] | None:
        """The box, the middle of its upper third, the places of furniture."""
        box = self.measured.get(form_id)
        return (box, *self.shapes.get(form_id, ((0.0, 0.0), []))) if box is not None else None

    def join_pictures(self, names: list[str], name: str, max_width: int) -> str:
        self._record_ai("join_pictures", names, name, max_width)
        return f"{name}.jpg" if names else ""

    def get_navmesh_facts(self, center: list[float], radius: float) -> dict[str, Any] | None:
        return self.navmesh_facts

    def player_own_move_ago(self) -> float:
        return self.own_move_ago

    def take_player_lines(self) -> list[tuple[str, bool]]:
        lines, self.player_lines = self.player_lines, []
        return lines

    def publish_module_texts(self, texts_json: str) -> None:
        self.module_texts = texts_json

    def publish_agent_state(self, state_json: str) -> None:
        self.agent_state = state_json

    def control_center_show(self, is_open: bool, tab: str = "", page: str = "") -> None:
        self.control_center = (bool(is_open), tab or self.control_center[1])

    def control_center_state(self) -> tuple[bool, str, str]:
        return (*self.control_center, self.menu_language)

    def request_screenshot(
        self, name: str, max_width: int, labels: Any = (), window: bool = False
    ) -> bool:
        return bool(name) and self._record_ai("request_screenshot", name, max_width, window)

    def keep_film(self, seconds: float) -> None:
        self._record_ai("keep_film", seconds)

    def request_film(
        self, name: str, seconds: float, frames: int, ahead: bool, zoom: float, max_width: int
    ) -> bool:
        return bool(name) and self._record_ai("request_film", name, seconds, frames, ahead, zoom)

    def is_hostile_to_actor(self, actor_id: int, target_id: int) -> bool | None:
        if actor_id == 0 or target_id == 0:
            return None
        return bool(self.hostility.get((int(actor_id), int(target_id)), False))

    def get_relationship_rank(self, actor_id: int, target_id: int) -> int | None:
        if actor_id == 0 or target_id == 0:
            return None
        return int(self.relationship_ranks.get((int(actor_id), int(target_id)), 0))

    def get_faction_reaction(self, actor_id: int, other_id: int) -> int | None:
        if actor_id == 0 or other_id == 0:
            return None
        return int(self.faction_reactions.get((int(actor_id), int(other_id)), 0))

    def get_heading_angle(
        self, ref_id: int, target_id: int, abs_angle: bool = False
    ) -> float | None:
        if ref_id == 0 or target_id == 0:
            return None
        ang = float(self.heading_angles.get((int(ref_id), int(target_id)), 0.0))
        return abs(ang) if abs_angle else ang

    def get_distance(self, ref_a_id: int, ref_b_id: int) -> float | None:
        if ref_a_id == 0 or ref_b_id == 0:
            return None
        if (ref_a_id, ref_b_id) in self.distances:
            return float(self.distances[(ref_a_id, ref_b_id)])
        return float(self.distances.get((ref_b_id, ref_a_id), 0.0))

    def has_magic_effect_with_keyword(self, actor_id: int, keyword_editor_id: str) -> bool | None:
        if actor_id == 0 or not keyword_editor_id:
            return None
        return (int(actor_id), str(keyword_editor_id)) in self.mgef_keywords

    def get_ref_details(self, ref_id: int) -> dict[str, Any] | None:
        if ref_id == 0:
            return None
        det = self.ref_details.get(int(ref_id))
        return dict(det) if det is not None else None

    def get_form_list(self, list_id: int, limit: int = 512) -> list[dict[str, Any]] | None:
        items = self.form_lists.get(int(list_id))
        return list(items[:limit]) if items is not None else None

    def form_list_has_form(self, list_id: int, form_id: int) -> bool | None:
        if list_id == 0 or form_id == 0:
            return None
        items = self.form_lists.get(int(list_id), ())
        return any(int(item.get("form_id", 0)) == int(form_id) for item in items)

    def get_crime_gold(self, faction_id: int) -> dict[str, Any] | None:
        cg = self.crime_gold.get(int(faction_id))
        return dict(cg) if cg is not None else None

    def get_player_extra(self) -> dict[str, Any] | None:
        return dict(self.player_extra)

    def initiate_flee(
        self,
        actor_id: int,
        flee_from_id: int,
        run_once: bool = True,
        knows: bool = True,
        combat_mode: bool = False,
        flee_from_dist: float = 500.0,
        flee_to_dist: float = 1000.0,
    ) -> bool:
        if actor_id == 0 or flee_from_id == 0:
            return False
        return self._record_ai(
            "initiate_flee",
            actor_id,
            flee_from_id,
            run_once,
            knows,
            combat_mode,
            flee_from_dist,
            flee_to_dist,
        )

    def set_run_once_package(self, actor_id: int, package_id: int) -> bool:
        return self._record_ai("set_run_once_package", actor_id, package_id)

    def put_created_package(
        self,
        actor_id: int,
        package_id: int,
        temp_package: bool = True,
        allow_from_furniture: bool = True,
    ) -> bool:
        return self._record_ai(
            "put_created_package", actor_id, package_id, temp_package, allow_from_furniture
        )

    def travel_to_ref(
        self, actor_id: int, target_id: int, radius: float = 64.0, speed: int = 0
    ) -> bool:
        return self._record_ai("travel_to_ref", actor_id, target_id, radius, speed)

    def clear_travel_package(self, actor_id: int) -> bool:
        return self._record_ai("clear_travel_package", actor_id)

    def end_interrupt_package(self, actor_id: int, skip_dialogue: bool = False) -> bool:
        return self._record_ai("end_interrupt_package", actor_id, skip_dialogue)

    def stop_alarm_on_actor(self, actor_id: int) -> bool:
        return self._record_ai("stop_alarm_on_actor", actor_id)

    def set_headtrack_target(self, actor_id: int, target_ref_id: int, track_type: int = 2) -> bool:
        return self._record_ai("set_headtrack_target", actor_id, target_ref_id, track_type)

    def set_headtrack_position(self, actor_id: int, x: float, y: float, z: float) -> bool:
        return self._record_ai("set_headtrack_position", actor_id, x, y, z)

    def clear_headtrack_target(
        self, actor_id: int, track_type: int = 2, default_hold: bool = False
    ) -> bool:
        return self._record_ai("clear_headtrack_target", actor_id, track_type, default_hold)

    def draw_weapon(self, actor_id: int, draw: bool = True) -> bool:
        actor = self._actor_dict(int(actor_id))
        if actor is not None:
            actor["is_weapon_drawn"] = bool(draw)
        return self._record_ai("draw_weapon", actor_id, draw)

    def set_dont_move(self, actor_id: int, dont_move: bool = True) -> bool:
        ext = self.actors_extended.get(int(actor_id))
        if ext is not None:
            ext["is_movement_blocked"] = bool(dont_move)
        return self._record_ai("set_dont_move", actor_id, dont_move)

    def stop_moving(self, actor_id: int, delta: float = 0.0) -> bool:
        return self._record_ai("stop_moving", actor_id, delta)

    def enable_ai(self, actor_id: int, enable: bool = True) -> bool:
        ext = self.actors_extended.get(int(actor_id))
        if ext is not None:
            ext["is_ai_enabled"] = bool(enable)
        return self._record_ai("enable_ai", actor_id, enable)

    def set_player_teammate(self, actor_id: int, teammate: bool = True) -> bool:
        if actor_id in (0, 0x14):
            return False
        actor = self._actor_dict(int(actor_id))
        if actor is not None:
            actor["is_player_teammate"] = bool(teammate)
        return self._record_ai("set_player_teammate", actor_id, teammate)

    def set_actor_behavior_flags(
        self,
        actor_id: int,
        no_bleedout_recovery: bool | None = None,
        attacking_disabled: bool | None = None,
        casting_disabled: bool | None = None,
        allow_pc_dialogue: bool | None = None,
    ) -> bool:
        return self._record_ai(
            "set_actor_behavior_flags",
            actor_id,
            no_bleedout_recovery,
            attacking_disabled,
            casting_disabled,
            allow_pc_dialogue,
        )

    def set_alpha(self, actor_id: int, alpha: float = 1.0) -> bool:
        return self._record_ai("set_alpha", actor_id, alpha)

    def set_expression(self, actor_id: int, idx: int, value: float) -> bool:
        return self._record_ai("set_expression", actor_id, idx, value)

    def clear_expression_override(self, actor_id: int) -> bool:
        return self._record_ai("clear_expression_override", actor_id)

    def play_idle(self, actor_id: int, idle_id: int, target_ref_id: int = 0) -> bool:
        return self._record_ai("play_idle", actor_id, idle_id, target_ref_id)

    def play_animation(
        self, actor_id: int, event_name: str = "", idle_id: int = 0, target_ref_id: int = 0
    ) -> bool | None:
        if (event_name or idle_id) in self.refused_animations:
            return False
        return self._record_ai("play_animation", actor_id, event_name or idle_id, target_ref_id)

    def stop_current_idle(self, actor_id: int, force: bool = True) -> bool:
        return self._record_ai("stop_current_idle", actor_id, force)

    def clear_furniture(self, actor_id: int) -> bool:
        actor = self._actor_dict(int(actor_id))
        if actor is not None:
            actor["sit_sleep_state"] = 0
        return self._record_ai("clear_furniture", actor_id)

    def interrupt_cast(self, actor_id: int, restore_magicka: bool = False) -> bool:
        return self._record_ai("interrupt_cast", actor_id, restore_magicka)

    def knock_explosion(
        self, actor_id: int, x: float, y: float, z: float, magnitude: float = 1.0
    ) -> bool:
        return self._record_ai("knock_explosion", actor_id, x, y, z, magnitude)

    def knock_paralyze(self, actor_id: int) -> bool:
        return self._record_ai("knock_paralyze", actor_id)

    def create_detection_event(
        self,
        actor_id: int,
        x: float,
        y: float,
        z: float,
        sound_level: int = 50,
        source_ref_id: int = 0,
    ) -> bool:
        return self._record_ai(
            "create_detection_event", actor_id, x, y, z, sound_level, source_ref_id
        )

    def kill_actor(self, actor_id: int) -> bool:
        if actor_id in (0, 0x14):
            return False
        actor = self._actor_dict(int(actor_id))
        if actor is not None:
            actor["is_dead"] = True
        return self._record_ai("kill_actor", actor_id)

    def resurrect_actor(
        self, actor_id: int, reset_inventory: bool = False, attach_3d: bool = True
    ) -> bool:
        if actor_id in (0, 0x14):
            return False
        actor = self._actor_dict(int(actor_id))
        if actor is not None:
            actor["is_dead"] = False
        return self._record_ai("resurrect_actor", actor_id, reset_inventory, attach_3d)

    def add_perk(self, actor_id: int, perk_id: int, rank: int = 0) -> bool:
        return self._record_ai("add_perk", actor_id, perk_id, rank)

    def remove_perk(self, actor_id: int, perk_id: int) -> bool:
        return self._record_ai("remove_perk", actor_id, perk_id)

    def add_shout(self, actor_id: int, shout_id: int) -> bool:
        return self._record_ai("add_shout", actor_id, shout_id)

    def unlock_word(self, actor_id: int, word_id: int) -> bool:
        return self._record_ai("unlock_word", actor_id, word_id)

    def set_default_outfit(self, actor_id: int, outfit_id: int, update_3d: bool = True) -> bool:
        return self._record_ai("set_default_outfit", actor_id, outfit_id, update_3d)

    def reset_inventory(self, actor_id: int, leveled_only: bool = False) -> bool:
        return self._record_ai("reset_inventory", actor_id, leveled_only)

    def end_dialogue(self, actor_id: int) -> bool:
        return self._record_ai("end_dialogue", actor_id)

    def mod_crime_gold(self, faction_id: int, amount: int, violent: bool = False) -> bool:
        cg = self.crime_gold.setdefault(
            int(faction_id),
            {
                "valid": True,
                "faction_form_id": int(faction_id),
                "total": 0,
                "violent": 0,
                "non_violent": 0,
                "is_player_enemy": False,
                "is_player_expelled": False,
            },
        )
        key = "violent" if violent else "non_violent"
        cg[key] = max(0, int(cg[key]) + int(amount))
        cg["total"] = int(cg["violent"]) + int(cg["non_violent"])
        return self._record_ai("mod_crime_gold", faction_id, amount, violent)

    def set_crime_gold(self, faction_id: int, gold: int, violent: bool = False) -> bool:
        if gold < 0:
            return False
        cg = self.crime_gold.setdefault(
            int(faction_id),
            {
                "valid": True,
                "faction_form_id": int(faction_id),
                "total": 0,
                "violent": 0,
                "non_violent": 0,
                "is_player_enemy": False,
                "is_player_expelled": False,
            },
        )
        cg["violent" if violent else "non_violent"] = int(gold)
        cg["total"] = int(cg["violent"]) + int(cg["non_violent"])
        return self._record_ai("set_crime_gold", faction_id, gold, violent)

    def clear_all_crime_gold(self, faction_id: int = 0) -> bool:
        targets = [int(faction_id)] if faction_id else list(self.crime_gold.keys())
        for fid in targets:
            if fid in self.crime_gold:
                self.crime_gold[fid].update({"total": 0, "violent": 0, "non_violent": 0})
        return self._record_ai("clear_all_crime_gold", faction_id)

    def player_pay_crime_gold(
        self, faction_id: int, remove_stolen: bool = True, go_to_jail: bool = False
    ) -> bool:
        self.clear_all_crime_gold(faction_id)
        return self._record_ai("player_pay_crime_gold", faction_id, remove_stolen, go_to_jail)

    def send_player_to_jail(
        self, faction_id: int, remove_inventory: bool = True, real_jail: bool = True
    ) -> bool:
        return self._record_ai("send_player_to_jail", faction_id, remove_inventory, real_jail)

    def set_faction_ally(
        self,
        faction_a_id: int,
        faction_b_id: int,
        self_friend: bool = False,
        other_friend: bool = False,
    ) -> bool:
        return self._record_ai(
            "set_faction_ally", faction_a_id, faction_b_id, self_friend, other_friend
        )

    def set_faction_enemy(
        self,
        faction_a_id: int,
        faction_b_id: int,
        self_neutral: bool = False,
        other_neutral: bool = False,
    ) -> bool:
        return self._record_ai(
            "set_faction_enemy", faction_a_id, faction_b_id, self_neutral, other_neutral
        )

    def steal_alarm(
        self,
        actor_id: int,
        thief_id: int,
        item_id: int,
        num: int = 1,
        total: int = 1,
        owner_id: int = 0,
        allow_warning: bool = True,
    ) -> bool:
        return self._record_ai(
            "steal_alarm", actor_id, thief_id, item_id, num, total, owner_id, allow_warning
        )

    def trespass_alarm(
        self, actor_id: int, trespasser_id: int, ownership_id: int = 0, crime: int = -1
    ) -> bool:
        return self._record_ai("trespass_alarm", actor_id, trespasser_id, ownership_id, crime)

    def clear_quest_alias(self, quest_id: int, alias_id: int = 0, alias_name: str = "") -> bool:
        key: int | str = alias_name.lower() if alias_name else alias_id
        self.quest_alias_refs.pop((quest_id, key), None)
        return self._record_ai("clear_quest_alias", quest_id, alias_id, alias_name)

    def activate_ref(
        self, ref_id: int, activator_id: int, default_processing_only: bool = False
    ) -> bool:
        return self._record_ai("activate_ref", ref_id, activator_id, default_processing_only)

    def set_lock(self, ref_id: int, locked: bool, lock_level: int = -1) -> bool:
        det = self.ref_details.get(int(ref_id))
        if det is not None:
            det["is_locked"] = bool(locked)
            if lock_level >= 0:
                det["lock_level"] = int(lock_level)
        return self._record_ai("set_lock", ref_id, locked, lock_level)

    def set_ref_owner(self, ref_id: int, owner_form_id: int = 0) -> bool:
        det = self.ref_details.get(int(ref_id))
        if det is not None:
            det["owner_form_id"] = int(owner_form_id)
        return self._record_ai("set_ref_owner", ref_id, owner_form_id)

    def set_ref_collision(self, ref_id: int, enabled: bool = True) -> bool:
        return self._record_ai("set_ref_collision", ref_id, enabled)

    def set_ref_display_name(self, ref_id: int, name: str, force: bool = True) -> bool:
        det = self.ref_details.get(int(ref_id))
        if det is not None:
            det["name"] = str(name)
        return self._record_ai("set_ref_display_name", ref_id, name, force)

    def move_to_nearest_navmesh(self, ref_id: int, min_offset: float = 0.0) -> bool:
        return self._record_ai("move_to_nearest_navmesh", ref_id, min_offset)

    def play_ref_animation(self, ref_id: int, from_seq: str, to_seq: str) -> bool:
        return self._record_ai("play_ref_animation", ref_id, from_seq, to_seq)

    def apply_effect_shader(self, ref_id: int, shader_id: int, duration: float = -1.0) -> bool:
        return self._record_ai("apply_effect_shader", ref_id, shader_id, duration)

    def apply_art_object(self, ref_id: int, art_id: int, duration: float = -1.0) -> bool:
        return self._record_ai("apply_art_object", ref_id, art_id, duration)

    def add_form_to_list(self, list_id: int, form_id: int) -> bool:
        bucket = self.form_lists.setdefault(int(list_id), [])
        if not any(int(item.get("form_id", 0)) == int(form_id) for item in bucket):
            form = self.forms.get(int(form_id)) or {
                "valid": True,
                "form_id": int(form_id),
                "local_form_id": int(form_id),
                "plugin_name": "Dynamic",
                "stable_key": f"Dynamic|0x{int(form_id):08X}",
                "form_type": 0,
                "editor_id": "",
                "name": "",
            }
            bucket.append(dict(form))
        return self._record_ai("add_form_to_list", list_id, form_id)

    def play_sound(self, sound_form_id: int, actor_id: int = 0) -> bool:
        return self._record_ai("play_sound", sound_form_id, actor_id)

    def add_skill_experience(self, skill_name: str, amount: float) -> bool:
        return self._record_ai("add_skill_experience", skill_name, amount)

    def set_god_mode(self, enabled: bool = True) -> bool:
        self.player_extra["is_god_mode"] = bool(enabled)
        return self._record_ai("set_god_mode", enabled)

    def set_player_ai_driven(self, enabled: bool = True) -> bool:
        return self._record_ai("set_player_ai_driven", enabled)

    # -- spf.player --------------------------------------------------------------------------

    def player_ui_state(self) -> dict[str, Any] | None:
        return self.ui_state

    def player_menu_items(self, menu: str) -> list[dict[str, Any]] | None:
        return self.menu_items.get(menu)

    def player_menu_value(self, menu: str, path: str) -> Any:
        return self.menu_values.get(path)

    def player_menu_invoke(self, menu: str, path: str, args: list[Any]) -> Any:
        self._record_ai("player_menu_invoke", menu, path, args)
        return None

    def player_menu_set(self, menu: str, path: str, value: Any) -> bool:
        self.menu_values[path] = value
        return True

    def player_menu_call(self, menu: str, method: str, args: list[Any]) -> bool:
        return self._record_ai("player_menu_call", menu, method, args)

    def player_menu_select(self, menu: str, index: int) -> bool:
        return self._record_ai("player_menu_select", menu, index)

    def player_show_menu(self, menu: str, show: bool) -> bool:
        return self._record_ai("player_show_menu", menu, show)

    def move_item(self, from_id: int, to_id: int, item_id: int, count: int) -> int | None:
        self._record_ai("move_item", from_id, to_id, item_id, count)
        bags: dict[int, list[dict[str, Any]]] = getattr(self, "inventories", {})
        held = next((i for i in bags.get(from_id, []) if i["form_id"] == item_id), None)
        if held is None or held.get("is_quest"):
            return 0
        went = min(int(held["count"]), count)
        held["count"] -= went
        if not held["count"]:
            bags[from_id].remove(held)
        there = bags.setdefault(to_id, [])
        same = next((i for i in there if i["form_id"] == item_id), None)
        if same is not None:
            same["count"] += went
        else:
            there.append({**held, "count": went, "worn": False})
        return went

    def drop_item(self, actor_id: int, item_id: int, count: int) -> int | None:
        self._record_ai("drop_item", actor_id, item_id, count)
        return 0xFF000001 if self.move_item(actor_id, 0, item_id, count) else 0

    def get_stolen_items(self, holder: int) -> list[dict[str, Any]] | None:
        return [dict(item) for item in self.stolen_items.get(holder, [])]

    def give_back_stolen(self, holder: int, owner: int, to: int) -> list[dict[str, Any]] | None:
        self._record_ai("give_back_stolen", holder, owner, to)
        items = self.stolen_items.get(holder, [])
        self.stolen_items[holder] = [i for i in items if i["owner_form_id"] != owner]
        return [dict(item) for item in items if item["owner_form_id"] == owner]

    def show_subtitle(self, speaker: int, text: str, seconds: float) -> bool:
        return self._record_ai("show_subtitle", speaker, text, seconds)

    def show_subtitle_as(self, name: str, text: str, seconds: float) -> bool:
        return self._record_ai("show_subtitle_as", name, text, seconds)

    def hide_subtitle_as(self) -> bool:
        return self._record_ai("hide_subtitle_as")

    def quiet_npcs(self, seconds: float) -> bool:
        return self._record_ai("quiet_npcs", seconds)

    def speech_voices(self) -> list[tuple[str, str, str, bool]]:
        return list(self.windows_voices)

    def speech_speak(self, text: str, voice: str, volume: int, rate: int) -> int:
        self._record_ai("speech_speak", text, voice, volume, rate)
        self.speech_lines += 1
        self.speech_now = 0
        return self.speech_lines

    def speech_stage(self, line: int) -> int:
        return self.speech_now if line == self.speech_lines else 1

    def speech_stop(self) -> None:
        self.speech_now = 1

    def get_relations(self, actor: int) -> list[dict[str, Any]] | None:
        return [dict(item) for item in self.relations.get(actor, [])]

    def get_vendor(self, actor: int) -> dict[str, Any] | None:
        return self.vendors.get(actor)

    def list_vendors(self) -> list[dict[str, Any]] | None:
        return list({v["faction_form_id"]: v for v in self.vendors.values()}.values())

    def vendor_takes(self, faction: int, item: int) -> bool | None:
        return (faction, item) not in self.vendor_refuses

    def get_combat_group(self, actor: int) -> list[int] | None:
        return []

    def get_ground_height(self, x: float, y: float, z: float) -> float | None:
        return 0.0

    def get_setting(self, name: str, ini: bool) -> bool | float | str | None:
        return self.settings.get(name)

    def set_game_setting(self, name: str, value: float) -> bool:
        if name not in self.settings:
            return False
        self.settings[name] = value
        return True

    def save_game(self, name: str) -> bool:
        return self._record_ai("save_game", name)

    def load_game(self, name: str) -> bool:
        return self._record_ai("load_game", name)

    def run_console(self, command: str, target: int) -> bool:
        return self._record_ai("run_console", command, target)

    def ask_question(self, question: int, text: str, options: list[str], cancel: int) -> bool:
        return self._record_ai("ask_question", question, text, options, cancel)

    def player_open_container(self, ref_id: int) -> bool:
        return self._record_ai("player_open_container", ref_id)

    def player_open_barter(self, actor_id: int) -> bool:
        return self._record_ai("player_open_barter", actor_id)

    def game_language(self) -> str:
        return "ENGLISH"

    def arm_reach(self, actor_id: int, x: float, y: float, z: float, hand: int, where: int) -> bool:
        return self._record_ai("arm_reach", actor_id, (x, y, z), hand)

    def arm_reach_stop(self, actor_id: int) -> None:
        self._record_ai("arm_reach_stop", actor_id)

    def body_drag(self, actor_id: int, body_id: int, limb: int, arm: bool) -> bool:
        self.dragging = {
            "active": True,
            "ended": "",
            "limb": "NPC R Hand [RHnd]",
            "gap": 5.0,
            "seconds": 1.0,
            "freed": 0,
            "passing": False,
        }
        return self._record_ai("body_drag", actor_id, body_id, limb, arm)

    def body_drag_stop(self, actor_id: int) -> None:
        self._record_ai("body_drag_stop", actor_id)
        self.dragging = None

    def body_drag_state(self, actor_id: int) -> dict[str, Any] | None:
        return getattr(self, "dragging", None)

    def player_look(self, yaw: float, pitch: float, glide: float) -> bool:
        return self._record_ai("player_look", yaw, pitch, glide)

    def player_hold_look(self, ref_id: int, glide: float, seconds: float) -> bool:
        self.held_look = int(ref_id)
        return self._record_ai("player_hold_look", ref_id, glide, seconds)

    def player_held_look(self) -> int:
        return self.held_look

    def cast_rays(self, rays: list[list[float]], layer: int) -> list[dict[str, Any]] | None:
        self._record_ai("cast_rays", rays, layer)
        free = {"hit": False, "distance": 0.0, "ref_id": 0, "layer": -1, "normal": {}}
        return [{**free, "pos": dict(zip("xyz", r[3:], strict=True)), **self.ray_hit} for r in rays]

    def find_overlaps(
        self,
        ref_id: int,
        center: list[float],
        radius: float,
        capsules: list[list[float]],
        ignore: list[int],
        min_depth: float,
    ) -> dict[str, Any] | None:
        self._record_ai("find_overlaps", ref_id, center, radius, capsules, ignore, min_depth)
        if self.overlaps is None:
            return None
        return {"found": [dict(f) for f in self.overlaps if f["two"] not in ignore], "unread": 0}

    def highlight(self, refs: list[int], color: list[float], seconds: float) -> bool:
        return self._record_ai("highlight", sorted(refs), color, seconds) and bool(refs)

    def highlight_frame(
        self, low: list[float], high: list[float], label: str, color: list[float], seconds: float
    ) -> None:
        self._record_ai("highlight_frame", low, high, label, color, seconds)

    def highlight_clear(self) -> None:
        self._record_ai("highlight_clear")

    def player_marks(self, refs: list[int]) -> list[dict[str, Any]] | None:
        return [dict(m) for m in self.marks if m["ref_id"] in refs]

    def player_view(self, first: bool) -> bool:
        return self._record_ai("player_view", first)

    def player_game_speed(self, multiplier: float) -> bool:
        return self._record_ai("player_game_speed", multiplier)

    def player_control_key(self, control: str) -> int:
        keys = {"Forward": 17, "Back": 31, "Strafe Left": 30, "Strafe Right": 32, "Jump": 57}
        keys |= {"Sprint": 56, "Sneak": 29, "Ready Weapon": 19, "Activate": 18, "Shout": 44}
        keys |= {"Right Attack/Block": 256, "Left Attack/Block": 257}
        return keys.get(control, 0)

    def find_door_route(self, start: int, goal: int) -> list[int] | None:
        def place(ref: int) -> int:
            at = self.ref_details.get(ref, {})
            return int(at.get("worldspace_form_id", 0) or at.get("cell_form_id", 0))

        routes: list[tuple[int, list[int]]] = [(place(start), [])]
        seen = set()
        while routes:
            here, route = routes.pop(0)
            if here == place(goal):
                return route
            if here in seen:
                continue
            seen.add(here)
            for door, at in self.ref_details.items():
                beyond = int(at.get("leads_to_form_id", 0))
                if beyond and place(door) == here and not at.get("is_locked"):
                    routes.append((place(beyond), [*route, door]))
        return None

    def player_hold_key(self, key: int, down: bool) -> bool:
        self.mutations.append(("player_hold_key", (key, down)))
        return True

    # -- spf.npc_control ---------------------------------------------------------------------

    def npc_control_support(self) -> int:
        return (1 << 10) - 1

    def _npc_hold(self, actor_id: int, bit: int, owner: str) -> bool:
        if not actor_id:
            return False
        self.npc_controls.setdefault(int(actor_id), {})[bit] = owner
        return True

    def npc_ai_state(self, actor_id: int) -> dict[str, Any] | None:
        if self._actor_dict(int(actor_id)) is None:
            return None
        state = dict(self.npc_ai_states.get(int(actor_id), {}))
        held = self.npc_controls.get(int(actor_id), {})
        return {**state, "form_id": int(actor_id), "controls": sum(held)}

    get_npc_ai_state = npc_ai_state  # its name inside run_read_batch

    def npc_packages(self, actor_id: int) -> list[dict[str, Any]] | None:
        ids = self.npc_package_lists.get(int(actor_id))
        if ids is None:
            return None
        return [self.forms.get(i, {"form_id": i}) for i in ids]

    def npc_override_package(self, actor_id: int, package_id: int, owner: str) -> bool:
        self._record_ai("npc_override_package", actor_id, package_id)
        return bool(package_id) and self._npc_hold(actor_id, 1 << 0, owner)

    def npc_travel(
        self,
        actor_id: int,
        form_id: int,
        point: list[float] | None,
        radius: float,
        speed: int,
        stay: bool,
        stop_on_combat: bool,
        timeout: float,
        owner: str,
    ) -> bool:
        place = tuple(point) if point else form_id
        self._record_ai("npc_travel", actor_id, place, radius, speed, stay, stop_on_combat, timeout)
        return form_id != actor_id and self._npc_hold(actor_id, 1 << 0, owner)

    def npc_use_furniture(
        self, actor_id: int, furniture_id: int, stop_on_combat: bool, timeout: float, owner: str
    ) -> bool:
        self._record_ai("npc_use_furniture", actor_id, furniture_id, stop_on_combat, timeout)
        return bool(furniture_id) and self._npc_hold(actor_id, 1 << 0, owner)

    def npc_follow(
        self, actor_id: int, target_id: int, near: float, far: float, owner: str
    ) -> bool:
        self._record_ai("npc_follow", actor_id, target_id, near, far)
        valid = bool(target_id) and target_id != actor_id
        return valid and self._npc_hold(actor_id, 1 << 0, owner)

    def npc_use_magic(
        self, actor_id: int, spell_id: int, target_id: int, seconds: float, owner: str
    ) -> bool:
        self._record_ai("npc_use_magic", actor_id, spell_id, target_id, seconds)
        return spell_id != 0 and self._npc_hold(actor_id, 1 << 0, owner)

    def npc_use_weapon(
        self, actor_id: int, target_id: int, ranged: bool, damage: bool, pause: float, owner: str
    ) -> bool:
        self._record_ai("npc_use_weapon", actor_id, target_id, ranged, damage, pause)
        return target_id not in (0, actor_id) and self._npc_hold(actor_id, 1 << 0, owner)

    def npc_wander(
        self, actor_id: int, form_id: int, point: list[float] | None, radius: float, owner: str
    ) -> bool:
        self._record_ai("npc_wander", actor_id, tuple(point) if point else form_id, radius)
        return form_id != actor_id and self._npc_hold(actor_id, 1 << 0, owner)

    def npc_edit_packages(
        self, actor_id: int, mode: int, packages: list[int], index: int, owner: str
    ) -> bool:
        self._record_ai("npc_edit_packages", actor_id, mode, tuple(packages), index)
        current = self.npc_package_lists.setdefault(int(actor_id), [])
        self.npc_package_originals.setdefault(int(actor_id), list(current))
        rest = [] if mode == 0 else [p for p in current if p not in packages]
        if mode != 2:
            at = len(rest) if index < 0 or mode == 0 else min(index, len(rest))
            rest[at:at] = packages
        self.npc_package_lists[int(actor_id)] = rest
        return self._npc_hold(actor_id, 1 << 1, owner)

    def npc_hold_position(self, actor_id: int, owner: str) -> bool:
        self._record_ai("npc_hold_position", actor_id)
        return self._npc_hold(actor_id, 1 << 2, owner)

    def npc_turn_to(self, actor_id: int, target_id: int, x: float, y: float, owner: str) -> bool:
        self._record_ai("npc_turn_to", actor_id, target_id, x, y)
        return self._npc_hold(actor_id, 1 << 2, owner)

    def npc_follow_with_offset(
        self,
        actor_id: int,
        target_id: int,
        x: float,
        y: float,
        z: float,
        catch_up: float,
        follow: float,
        owner: str,
    ) -> bool:
        self._record_ai("npc_follow_with_offset", actor_id, target_id, x, y, z, catch_up, follow)
        valid = bool(target_id) and target_id != actor_id
        return valid and self._npc_hold(actor_id, 1 << 2, owner)

    def npc_pin_combat_target(self, actor_id: int, target_id: int, owner: str) -> bool:
        self._record_ai("npc_pin_combat_target", actor_id, target_id)
        valid = bool(target_id) and target_id != actor_id
        return valid and self._npc_hold(actor_id, 1 << 3, owner)

    def npc_block_combat(self, actor_id: int, seconds: float, stop: bool, owner: str) -> bool:
        self._record_ai("npc_block_combat", actor_id, seconds, stop)
        return seconds > 0 and self._npc_hold(actor_id, 1 << 4, owner)

    def npc_deny_combat_actions(self, actor_id: int, mask: int, owner: str) -> bool:
        self._record_ai("npc_deny_combat_actions", actor_id, mask)
        return self._npc_hold(actor_id, 1 << 5, owner)

    def npc_force_sneak(self, actor_id: int, owner: str) -> bool:
        self._record_ai("npc_force_sneak", actor_id)
        return self._npc_hold(actor_id, 1 << 6, owner)

    def npc_set_voice_type(self, actor_id: int, voice_type_id: int, owner: str) -> bool:
        self._record_ai("npc_set_voice_type", actor_id, voice_type_id)
        return bool(voice_type_id) and self._npc_hold(actor_id, 1 << 7, owner)

    def npc_set_home(self, actor_id: int, ref_id: int, owner: str) -> bool:
        self._record_ai("npc_set_home", actor_id, ref_id)
        return bool(ref_id) and self._npc_hold(actor_id, 1 << 8, owner)

    def npc_override_actor_value(self, actor_id: int, name: str, value: float, owner: str) -> bool:
        self._record_ai("npc_override_actor_value", actor_id, name, value)
        return self._npc_hold(actor_id, 1 << 9, owner)

    def _npc_drop(self, actor_id: int, bits: list[int]) -> None:
        held = self.npc_controls.get(actor_id, {})
        for bit in bits:
            held.pop(bit, None)
        if 1 << 1 in bits and actor_id in self.npc_package_originals:
            self.npc_package_lists[actor_id] = self.npc_package_originals.pop(actor_id)
        if not held:
            self.npc_controls.pop(actor_id, None)

    def npc_release(self, actor_id: int, facets: int, owner: str, force: bool) -> bool:
        self._record_ai("npc_release", actor_id, facets)
        held = self.npc_controls.get(int(actor_id), {})
        ours = [bit for bit, who in held.items() if bit & facets and (force or who == owner)]
        self._npc_drop(int(actor_id), ours)
        return bool(actor_id)

    def npc_release_owner(self, owner: str) -> bool:
        for actor_id, held in list(self.npc_controls.items()):
            self._npc_drop(actor_id, [bit for bit, who in held.items() if who == owner])
        return bool(owner)
