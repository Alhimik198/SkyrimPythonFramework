#include "Runtime/NativeBindings.h"

#include "Engine/ArmReach.h"
#include "Engine/BodyDrag.h"
#include "Engine/Catalog.h"
#include "Engine/Film.h"
#include "Engine/GameApi.h"
#include "Engine/NpcControl.h"
#include "Engine/Observe.h"
#include "Engine/PictureFile.h"
#include "Engine/PlayerControl.h"
#include "Engine/PlayerView.h"
#include "Engine/Highlight.h"
#include "Engine/Shapes.h"
#include "Engine/Question.h"
#include "Engine/Inspect.h"
#include "Engine/ItemMoves.h"
#include "Engine/StolenItems.h"
#include "Engine/QuietNpcs.h"
#include "Engine/Speech.h"
#include "Engine/Subtitles.h"
#include "Engine/WorldFacts.h"
#include "Runtime/RuntimeTelemetry.h"
#include "UI/AgentChat.h"
#include "UI/AgentTab.h"
#include "UI/ControlCenter.h"
#include "UI/Localization.h"

#pragma warning(push)
#pragma warning(disable : 4127 4456 4457 4458 4459 4996)
#include <pybind11/stl.h>
#pragma warning(pop)

namespace py = pybind11;

namespace
{
	// See Runtime/PyText.h for names that are not UTF-8.
	py::str GameText(const std::string& a_text)
	{
		return py::cast(a_text);
	}

	py::object JsonToPy(const nlohmann::json& a_json)
	{
		if (a_json.is_null()) return py::none();
		if (a_json.is_boolean()) return py::bool_(a_json.get<bool>());
		if (a_json.is_number_float()) return py::float_(a_json.get<double>());
		if (a_json.is_number()) return py::int_(a_json.get<std::int64_t>());
		if (a_json.is_string()) return GameText(a_json.get_ref<const std::string&>());
		if (a_json.is_array()) {
			py::list out;
			for (const auto& item : a_json) out.append(JsonToPy(item));
			return out;
		}
		py::dict out;
		for (const auto& [key, item] : a_json.items()) out[py::str(key)] = JsonToPy(item);
		return out;
	}

	template <class F>
	py::object AskJson(F&& a_fn)
	{
		std::optional<nlohmann::json> res;
		{
			SPF::Runtime::WorkerRelease release;
			res = a_fn();
		}
		return res ? JsonToPy(*res) : py::object(py::none());
	}

	py::dict PointToDict(const RE::NiPoint3& a_p)
	{
		py::dict d;
		d["x"] = a_p.x;
		d["y"] = a_p.y;
		d["z"] = a_p.z;
		return d;
	}

	py::dict AiStateToDict(RE::FormID a_actorId, const SPF::Engine::NpcControl::AiState& a_state)
	{
		py::dict d;
		d["form_id"] = a_actorId;
		d["package"] = a_state.package ? py::object(SPF::Runtime::FormSnapshotToPyDict(*a_state.package)) : py::object(py::none());
		d["package_type"] = a_state.packageType;
		d["procedure_index"] = a_state.procedureIndex;
		d["activity"] = a_state.activity;
		d["busy"] = a_state.busy;
		d["in_combat"] = a_state.inCombat;
		d["is_fleeing"] = a_state.fleeing;
		d["is_sneaking"] = a_state.sneaking;
		d["combat_target_id"] = a_state.combatTarget;
		d["combat_target_ids"] = a_state.combatTargets;
		d["controls"] = a_state.controls;
		d["scene_id"] = a_state.scene;
		return d;
	}

	py::dict RefDetailsToDict(const SPF::Engine::RefDetailsSnapshot& a_r)
	{
		py::dict d;
		d["valid"] = a_r.valid;
		d["form_id"] = a_r.formId;
		d["base_form_id"] = a_r.baseFormId;
		d["base_editor_id"] = a_r.baseEditorId;
		d["stable_key"] = a_r.stableKey;
		d["name"] = a_r.name;
		d["editor_id"] = a_r.editorId;
		d["form_type"] = a_r.formType;
		d["pos"] = SPF::Runtime::Vec3ToPyDict(a_r.pos);
		d["angle"] = SPF::Runtime::Vec3ToPyDict(a_r.angle);
		d["has_start_position"] = a_r.hasStartPosition;
		d["start_pos"] = SPF::Runtime::Vec3ToPyDict(a_r.startPos);
		d["start_angle"] = SPF::Runtime::Vec3ToPyDict(a_r.startAngle);
		d["scale"] = a_r.scale;
		d["cell_form_id"] = a_r.cellFormId;
		d["worldspace_form_id"] = a_r.worldspaceFormId;
		d["location_form_id"] = a_r.locationFormId;
		d["location_name"] = a_r.locationName;
		d["owner_form_id"] = a_r.ownerFormId;
		d["linked_ref_form_id"] = a_r.linkedRefFormId;
		d["leads_to_form_id"] = a_r.leadsToFormId;
		d["leads_to_pos"] = SPF::Runtime::Vec3ToPyDict(a_r.leadsToPos);
		d["is_actor"] = a_r.isActor;
		d["is_dead"] = a_r.isDead;
		d["is_disabled"] = a_r.isDisabled;
		d["is_3d_loaded"] = a_r.is3dLoaded;
		d["is_locked"] = a_r.isLocked;
		d["lock_level"] = a_r.lockLevel;
		d["is_crime_to_activate"] = a_r.isCrimeToActivate;
		d["is_off_limits"] = a_r.isOffLimits;
		d["has_quest_object"] = a_r.hasQuestObject;
		d["is_activation_blocked"] = a_r.isActivationBlocked;
		return d;
	}

	py::dict CrimeGoldToDict(const SPF::Engine::CrimeGoldSnapshot& a_c)
	{
		py::dict d;
		d["valid"] = a_c.valid;
		d["faction_form_id"] = a_c.factionFormId;
		d["total"] = a_c.total;
		d["violent"] = a_c.violent;
		d["non_violent"] = a_c.nonViolent;
		d["is_player_enemy"] = a_c.isPlayerEnemy;
		d["is_player_expelled"] = a_c.isPlayerExpelled;
		return d;
	}

	py::dict PlayerExtraToDict(const SPF::Engine::PlayerExtraSnapshot& a_p)
	{
		py::dict d;
		d["valid"] = a_p.valid;
		d["is_god_mode"] = a_p.isGodMode;
		d["is_grabbing"] = a_p.isGrabbing;
		d["grabbed_ref_form_id"] = a_p.grabbedRefFormId;
		d["command_actor_form_id"] = a_p.commandActorFormId;
		return d;
	}
}

namespace SPF::Runtime
{
	void RegisterGameApiV5Bindings(py::module_& a_m)
	{
		// Sync read queries (ALWAYS release Python GIL before dispatching onto GameThreadDispatcher!)
		a_m.def("has_line_of_sight", [](std::uint32_t a_observerId, std::uint32_t a_targetId) -> py::object {
			std::optional<bool> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = SPF::Engine::GameApi::HasLineOfSight(a_observerId, a_targetId);
			}
			return res ? py::object(py::bool_(*res)) : py::none();
		}, py::arg("observer_id"), py::arg("target_id"));

		a_m.def("is_hostile_to_actor", [](std::uint32_t a_actorId, std::uint32_t a_targetId) -> py::object {
			std::optional<bool> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = SPF::Engine::GameApi::IsHostileToActor(a_actorId, a_targetId);
			}
			return res ? py::object(py::bool_(*res)) : py::none();
		}, py::arg("actor_id"), py::arg("target_id"));

		a_m.def("get_relationship_rank", [](std::uint32_t a_actorId, std::uint32_t a_targetId) -> py::object {
			std::optional<std::int32_t> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = SPF::Engine::GameApi::GetRelationshipRank(a_actorId, a_targetId);
			}
			return res ? py::object(py::int_(*res)) : py::none();
		}, py::arg("actor_id"), py::arg("target_id"));

		a_m.def("get_faction_reaction", [](std::uint32_t a_actorId, std::uint32_t a_otherId) -> py::object {
			std::optional<std::int32_t> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = SPF::Engine::GameApi::GetFactionReaction(a_actorId, a_otherId);
			}
			return res ? py::object(py::int_(*res)) : py::none();
		}, py::arg("actor_id"), py::arg("other_id"));

		a_m.def("get_heading_angle", [](std::uint32_t a_refId, std::uint32_t a_targetId, bool a_abs) -> py::object {
			std::optional<float> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = SPF::Engine::GameApi::GetHeadingAngle(a_refId, a_targetId, a_abs);
			}
			return res ? py::object(py::float_(*res)) : py::none();
		}, py::arg("ref_id"), py::arg("target_id"), py::arg("abs_angle") = false);

		a_m.def("get_distance", [](std::uint32_t a_refAId, std::uint32_t a_refBId) -> py::object {
			std::optional<float> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = SPF::Engine::GameApi::GetDistance(a_refAId, a_refBId);
			}
			return res ? py::object(py::float_(*res)) : py::none();
		}, py::arg("ref_a_id"), py::arg("ref_b_id"));

		a_m.def("has_magic_effect_with_keyword", [](std::uint32_t a_actorId, const std::string& a_kwEditorId) -> py::object {
			std::optional<bool> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = SPF::Engine::GameApi::HasMagicEffectWithKeyword(a_actorId, a_kwEditorId);
			}
			return res ? py::object(py::bool_(*res)) : py::none();
		}, py::arg("actor_id"), py::arg("keyword_editor_id"));

		a_m.def("get_ref_details", [](std::uint32_t a_refId) -> py::object {
			std::optional<SPF::Engine::RefDetailsSnapshot> snap;
			{
				SPF::Runtime::WorkerRelease release;
				snap = SPF::Engine::GameApi::GetRefDetails(a_refId);
			}
			return (snap && snap->valid) ? py::object(RefDetailsToDict(*snap)) : py::none();
		}, py::arg("ref_id"));

		a_m.def("get_form_list", [](std::uint32_t a_listId, std::size_t a_limit) -> py::object {
			std::optional<std::vector<SPF::Engine::FormSnapshot>> items;
			{
				SPF::Runtime::WorkerRelease release;
				items = SPF::Engine::GameApi::GetFormList(a_listId, a_limit);
			}
			if (!items) return py::none();
			py::list out;
			for (const auto& item : *items) {
				out.append(FormSnapshotToPyDict(item));
			}
			return out;
		}, py::arg("list_id"), py::arg("limit") = 512);

		a_m.def("form_list_has_form", [](std::uint32_t a_listId, std::uint32_t a_formId) -> py::object {
			std::optional<bool> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = SPF::Engine::GameApi::FormListHasForm(a_listId, a_formId);
			}
			return res ? py::object(py::bool_(*res)) : py::none();
		}, py::arg("list_id"), py::arg("form_id"));

		a_m.def("get_crime_gold", [](std::uint32_t a_factionId) -> py::object {
			std::optional<SPF::Engine::CrimeGoldSnapshot> snap;
			{
				SPF::Runtime::WorkerRelease release;
				snap = SPF::Engine::GameApi::GetCrimeGold(a_factionId);
			}
			return (snap && snap->valid) ? py::object(CrimeGoldToDict(*snap)) : py::none();
		}, py::arg("faction_id"));

		a_m.def("get_player_extra", []() -> py::object {
			std::optional<SPF::Engine::PlayerExtraSnapshot> snap;
			{
				SPF::Runtime::WorkerRelease release;
				snap = SPF::Engine::GameApi::GetPlayerExtra();
			}
			return (snap && snap->valid) ? py::object(PlayerExtraToDict(*snap)) : py::none();
		});

		// Reversible NPC control (spf.npc_control)
		{
			using Npc = SPF::Engine::NpcControl;
			a_m.def("npc_control_support", []() { return Npc::GetSingleton()->SupportedFacets(); });
			a_m.def("npc_ai_state", [](RE::FormID a_actorId) -> py::object {
				std::optional<Npc::AiState> state;
				{
					SPF::Runtime::WorkerRelease release;
					state = Npc::GetSingleton()->GetAiState(a_actorId);
				}
				if (!state) return py::none();
				return AiStateToDict(a_actorId, *state);
			}, py::arg("actor_id"));
			a_m.def("npc_packages", [](RE::FormID a_actorId) -> py::object {
				std::optional<std::vector<SPF::Engine::FormSnapshot>> packages;
				{
					SPF::Runtime::WorkerRelease release;
					packages = Npc::GetSingleton()->GetPackages(a_actorId);
				}
				if (!packages) return py::none();
				py::list out;
				for (const auto& pkg : *packages) out.append(FormSnapshotToPyDict(pkg));
				return out;
			}, py::arg("actor_id"));
			a_m.def("npc_override_package", [](RE::FormID a_actor, RE::FormID a_package, std::string a_owner) {
				return Npc::GetSingleton()->OverridePackage(a_actor, a_package, std::move(a_owner));
			});
			a_m.def("npc_edit_packages", [](RE::FormID a_actor, std::uint32_t a_mode, std::vector<RE::FormID> a_packages, std::int32_t a_index, std::string a_owner) {
				return Npc::GetSingleton()->EditPackages(a_actor, a_mode, std::move(a_packages), a_index, std::move(a_owner));
			});
			a_m.def("npc_hold_position", [](RE::FormID a_actor, std::string a_owner) {
				return Npc::GetSingleton()->HoldPosition(a_actor, std::move(a_owner));
			});
			a_m.def("npc_turn_to", [](RE::FormID a_actor, RE::FormID a_target, float a_x, float a_y, std::string a_owner) {
				return Npc::GetSingleton()->TurnTo(a_actor, a_target, a_x, a_y, std::move(a_owner));
			});
			a_m.def("npc_follow_with_offset", [](RE::FormID a_actor, RE::FormID a_target, float a_x, float a_y, float a_z, float a_catchUp, float a_follow, std::string a_owner) {
				return Npc::GetSingleton()->FollowWithOffset(a_actor, a_target, a_x, a_y, a_z, a_catchUp, a_follow, std::move(a_owner));
			});
			a_m.def("npc_pin_combat_target", [](RE::FormID a_actor, RE::FormID a_target, std::string a_owner) {
				return Npc::GetSingleton()->PinCombatTarget(a_actor, a_target, std::move(a_owner));
			});
			a_m.def("npc_block_combat", [](RE::FormID a_actor, float a_seconds, bool a_stop, std::string a_owner) {
				return Npc::GetSingleton()->BlockCombat(a_actor, a_seconds, a_stop, std::move(a_owner));
			});
			a_m.def("npc_deny_combat_actions", [](RE::FormID a_actor, std::uint32_t a_mask, std::string a_owner) {
				return Npc::GetSingleton()->DenyCombatActions(a_actor, a_mask, std::move(a_owner));
			});
			a_m.def("npc_force_sneak", [](RE::FormID a_actor, std::string a_owner) {
				return Npc::GetSingleton()->ForceSneak(a_actor, std::move(a_owner));
			});
			a_m.def("npc_set_voice_type", [](RE::FormID a_actor, RE::FormID a_voice, std::string a_owner) {
				return Npc::GetSingleton()->SetVoiceType(a_actor, a_voice, std::move(a_owner));
			});
			a_m.def("npc_set_home", [](RE::FormID a_actor, RE::FormID a_ref, std::string a_owner) {
				return Npc::GetSingleton()->SetHome(a_actor, a_ref, std::move(a_owner));
			});
			a_m.def("npc_override_actor_value", [](RE::FormID a_actor, std::string a_av, float a_value, std::string a_owner) {
				return Npc::GetSingleton()->OverrideActorValue(a_actor, std::move(a_av), a_value, std::move(a_owner));
			});
			// A place is a form id, or a point (None, None) = where the NPC stands.
			using Point = std::optional<std::array<float, 3>>;
			static const auto where = [](RE::FormID a_form, const Point& a_point) {
				Npc::Where out{ a_form, std::nullopt };
				if (a_point) out.point = RE::NiPoint3{ (*a_point)[0], (*a_point)[1], (*a_point)[2] };
				return out;
			};
			a_m.def("npc_travel", [](RE::FormID a_actor, RE::FormID a_form, Point a_point, float a_radius, std::uint8_t a_speed, bool a_stay, bool a_stopOnCombat, float a_timeout, std::string a_owner) {
				return Npc::GetSingleton()->Travel(a_actor, where(a_form, a_point), { a_radius, a_speed, a_stay, a_stopOnCombat, a_timeout }, std::move(a_owner));
			});
			a_m.def("npc_use_furniture", [](RE::FormID a_actor, RE::FormID a_furniture, bool a_stopOnCombat, float a_timeout, std::string a_owner) {
				return Npc::GetSingleton()->UseFurniture(a_actor, a_furniture, { .stay = true, .stopOnCombat = a_stopOnCombat, .timeout = a_timeout }, std::move(a_owner));
			});
			a_m.def("npc_follow", [](RE::FormID a_actor, RE::FormID a_target, float a_min, float a_max, std::string a_owner) {
				return Npc::GetSingleton()->Follow(a_actor, a_target, a_min, a_max, std::move(a_owner));
			});
			a_m.def("npc_use_magic", [](RE::FormID a_actor, RE::FormID a_spell, RE::FormID a_target, float a_seconds, std::string a_owner) {
				return Npc::GetSingleton()->UseMagic(a_actor, a_spell, a_target, a_seconds, std::move(a_owner));
			});
			a_m.def("npc_use_weapon", [](RE::FormID a_actor, RE::FormID a_target, bool a_ranged, bool a_damage, float a_pause, std::string a_owner) {
				return Npc::GetSingleton()->UseWeapon(a_actor, a_target, a_ranged, a_damage, a_pause, std::move(a_owner));
			});
			a_m.def("npc_wander", [](RE::FormID a_actor, RE::FormID a_form, Point a_point, float a_radius, std::string a_owner) {
				return Npc::GetSingleton()->Wander(a_actor, where(a_form, a_point), a_radius, std::move(a_owner));
			});
			a_m.def("npc_release", [](RE::FormID a_actor, std::uint32_t a_facets, std::string a_owner, bool a_force) {
				return Npc::GetSingleton()->Release(a_actor, a_facets, std::move(a_owner), a_force);
			});
			a_m.def("npc_release_owner", [](std::string a_owner) {
				return Npc::GetSingleton()->ReleaseOwner(std::move(a_owner));
			});
		}

		// Async validated mutations
		a_m.def("initiate_flee", &SPF::Engine::GameApi::InitiateFlee,
			py::arg("actor_id"), py::arg("flee_from_id"),
			py::arg("run_once") = true, py::arg("knows") = true, py::arg("combat_mode") = false,
			py::arg("flee_from_dist") = 500.0f, py::arg("flee_to_dist") = 1000.0f);
		a_m.def("set_run_once_package", &SPF::Engine::GameApi::SetRunOncePackage,
			py::arg("actor_id"), py::arg("package_id"));
		a_m.def("put_created_package", &SPF::Engine::GameApi::PutCreatedPackage,
			py::arg("actor_id"), py::arg("package_id"),
			py::arg("temp_package") = true, py::arg("allow_from_furniture") = true);
		a_m.def("travel_to_ref", &SPF::Engine::GameApi::TravelToRef,
			py::arg("actor_id"), py::arg("target_id"), py::arg("radius") = 64.0f, py::arg("speed") = 0);
		a_m.def("clear_travel_package", &SPF::Engine::GameApi::ClearTravelPackage, py::arg("actor_id"));
		a_m.def("end_interrupt_package", &SPF::Engine::GameApi::EndInterruptPackage,
			py::arg("actor_id"), py::arg("skip_dialogue") = false);
		a_m.def("stop_alarm_on_actor", &SPF::Engine::GameApi::StopAlarmOnActor,
			py::arg("actor_id"));
		a_m.def("set_headtrack_target", &SPF::Engine::GameApi::SetHeadtrackTarget,
			py::arg("actor_id"), py::arg("target_ref_id"), py::arg("track_type") = 2);
		a_m.def("set_headtrack_position", &SPF::Engine::GameApi::SetHeadtrackPosition,
			py::arg("actor_id"), py::arg("x"), py::arg("y"), py::arg("z"));
		a_m.def("clear_headtrack_target", &SPF::Engine::GameApi::ClearHeadtrackTarget,
			py::arg("actor_id"), py::arg("track_type") = 2, py::arg("default_hold") = false);
		a_m.def("draw_weapon", &SPF::Engine::GameApi::DrawWeapon,
			py::arg("actor_id"), py::arg("draw") = true);
		a_m.def("set_dont_move", &SPF::Engine::GameApi::SetDontMove,
			py::arg("actor_id"), py::arg("dont_move") = true);
		a_m.def("stop_moving", &SPF::Engine::GameApi::StopMoving,
			py::arg("actor_id"), py::arg("delta") = 0.0f);
		a_m.def("enable_ai", &SPF::Engine::GameApi::EnableAI,
			py::arg("actor_id"), py::arg("enable") = true);
		a_m.def("set_player_teammate", &SPF::Engine::GameApi::SetPlayerTeammate,
			py::arg("actor_id"), py::arg("teammate") = true);
		a_m.def("set_actor_behavior_flags", &SPF::Engine::GameApi::SetActorBehaviorFlags,
			py::arg("actor_id"),
			py::arg("no_bleedout_recovery") = std::nullopt,
			py::arg("attacking_disabled") = std::nullopt,
			py::arg("casting_disabled") = std::nullopt,
			py::arg("allow_pc_dialogue") = std::nullopt);
		a_m.def("set_alpha", &SPF::Engine::GameApi::SetAlpha,
			py::arg("actor_id"), py::arg("alpha") = 1.0f);
		a_m.def("set_expression", &SPF::Engine::GameApi::SetExpression,
			py::arg("actor_id"), py::arg("idx"), py::arg("value"));
		a_m.def("clear_expression_override", &SPF::Engine::GameApi::ClearExpressionOverride,
			py::arg("actor_id"));
		a_m.def("play_animation", [](std::uint32_t a_actorId, std::string a_event, std::uint32_t a_idleId, std::uint32_t a_targetId) -> py::object {
			std::optional<bool> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = SPF::Engine::GameApi::PlayAnimation(a_actorId, std::move(a_event), a_idleId, a_targetId);
			}
			return res ? py::object(py::bool_(*res)) : py::none();
		}, py::arg("actor_id"), py::arg("event_name") = "", py::arg("idle_id") = 0, py::arg("target_ref_id") = 0);
		// What a script sees of the game: clips, body parts, sounds, paths, pictures.
		a_m.def("get_active_clips", [](RE::FormID a_actorId) -> py::object {
			std::optional<std::vector<SPF::Engine::Observe::Clip>> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = SPF::Engine::Observe::GetActiveClips(a_actorId);
			}
			if (!res) return py::none();
			py::list out;
			for (const auto& c : *res) {
				py::dict d;
				d["node"] = GameText(c.node);
				d["animation"] = GameText(c.animation);
				d["time"] = c.time;
				d["duration"] = c.duration;
				d["speed"] = c.speed;
				d["looping"] = c.looping;
				d["finished"] = c.finished;
				out.append(d);
			}
			return out;
		}, py::arg("actor_id"));
		a_m.def("arm_reach", &SPF::Engine::ArmReach::Start, py::arg("actor_id"), py::arg("x"), py::arg("y"), py::arg("z"),
			py::arg("hand"), py::arg("where"), py::call_guard<SPF::Runtime::WorkerRelease>());
		a_m.def("arm_reach_stop", &SPF::Engine::ArmReach::Stop, py::arg("actor_id"), py::call_guard<SPF::Runtime::WorkerRelease>());
		a_m.def("arm_reach_state", [](RE::FormID a_actorId) -> py::object {
			const auto state = SPF::Engine::ArmReach::Get(a_actorId);
			if (!state) return py::none();
			py::dict out;
			out["weight"] = state->weight;
			out["distance"] = state->distance;
			out["frames"] = state->frames;
			return out;
		}, py::arg("actor_id"));
		a_m.def("body_drag", &SPF::Engine::BodyDrag::Start, py::arg("actor_id"), py::arg("body_id"), py::arg("limb"), py::arg("arm"),
			py::call_guard<SPF::Runtime::WorkerRelease>());
		a_m.def("body_drag_stop", &SPF::Engine::BodyDrag::Stop, py::arg("actor_id"), py::call_guard<SPF::Runtime::WorkerRelease>());
		a_m.def("body_drag_state", [](RE::FormID a_actorId) -> py::object {
			const auto state = SPF::Engine::BodyDrag::Get(a_actorId);
			if (!state) return py::none();
			py::dict out;
			out["active"] = state->active;
			out["ended"] = state->ended;
			out["limb"] = GameText(state->limb);
			out["gap"] = state->gap;
			out["seconds"] = state->seconds;
			out["freed"] = state->freed;
			out["passing"] = state->passing;
			return out;
		}, py::arg("actor_id"));
		a_m.def("get_node_positions", [](RE::FormID a_refId, std::vector<std::string> a_names) -> py::object {
			std::optional<std::map<std::string, RE::NiPoint3>> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = SPF::Engine::Observe::GetNodePositions(a_refId, std::move(a_names));
			}
			if (!res) return py::none();
			py::dict out;
			for (const auto& [name, pos] : *res) out[py::str(name)] = PointToDict(pos);
			return out;
		}, py::arg("ref_id"), py::arg("names"));
		a_m.def("get_recent_sounds", [](float a_seconds, float a_radius) -> py::object {
			std::optional<std::vector<SPF::Engine::Observe::Sound>> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = SPF::Engine::Observe::GetRecentSounds(a_seconds, a_radius);
			}
			if (!res) return py::none();
			py::list out;
			for (const auto& s : *res) {
				py::dict d;
				d["name"] = GameText(s.name);
				d["category"] = GameText(s.category);
				d["descriptor_id"] = s.descriptorId;
				d["pos"] = PointToDict(s.pos);
				d["distance"] = s.distance;
				d["volume"] = s.volume;
				d["duration"] = s.duration;
				d["age"] = s.age;
				d["is_playing"] = s.playing;
				d["file_hash"] = py::make_tuple(s.file, s.dir);
				out.append(d);
			}
			return out;
		}, py::arg("seconds"), py::arg("radius"));
		a_m.def("find_path", [](std::array<float, 3> a_from, std::array<float, 3> a_to) -> py::object {
			std::optional<SPF::Engine::Observe::Path> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = SPF::Engine::Observe::FindPath({ a_from[0], a_from[1], a_from[2] }, { a_to[0], a_to[1], a_to[2] });
			}
			if (!res) return py::none();
			py::list points;
			for (const auto& p : res->points) points.append(PointToDict(p));
			py::dict d;
			d["reachable"] = res->reachable;
			d["note"] = res->note;
			d["points"] = points;
			return d;
		}, py::arg("start"), py::arg("goal"));
		a_m.def("get_navmesh", [](std::array<float, 3> a_center, float a_radius) -> py::object {
			std::optional<std::vector<float>> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = SPF::Engine::Observe::GetNavmesh({ a_center[0], a_center[1], a_center[2] }, a_radius);
			}
			return res ? py::cast(*res) : py::object(py::none());
		}, py::arg("center"), py::arg("radius"));
		a_m.def("get_origin", [](RE::FormID a_id) { return AskJson([=] { return SPF::Engine::Inspect::GetOrigin(a_id); }); }, py::arg("form_id"));
		a_m.def("get_links", [](RE::FormID a_id) { return AskJson([=] { return SPF::Engine::Inspect::GetLinks(a_id); }); }, py::arg("ref_id"));
		a_m.def("get_sources", [](std::array<float, 3> a_at, float a_radius) {
			return AskJson([=] { return SPF::Engine::Inspect::GetSources({ a_at[0], a_at[1], a_at[2] }, a_radius); });
		}, py::arg("center"), py::arg("radius"));
		a_m.def("get_navmesh_facts", [](std::array<float, 3> a_at, float a_radius) {
			return AskJson([=] { return SPF::Engine::Inspect::GetNavmeshFacts({ a_at[0], a_at[1], a_at[2] }, a_radius); });
		}, py::arg("center"), py::arg("radius"));
		a_m.def("request_screenshot", [](std::string a_name, std::uint32_t a_maxWidth, const std::vector<std::tuple<float, float, std::string, std::uint32_t>>& a_labels, bool a_window) {
			std::vector<SPF::Engine::Observe::Label> labels;
			for (const auto& [x, y, digits, color] : a_labels) labels.push_back({ x, y, digits, color });
			return SPF::Engine::Observe::RequestScreenshot(std::move(a_name), a_maxWidth, std::move(labels), a_window);
		}, py::arg("name"), py::arg("max_width"), py::arg("labels") = py::list(), py::arg("window") = false);
		a_m.def("join_pictures", [](const std::vector<std::string>& a_names, const std::string& a_name, std::uint32_t a_maxWidth) {
			SPF::Runtime::WorkerRelease release;
			return SPF::Engine::PictureFile::Join(a_names, a_name, a_maxWidth).path;
		}, py::arg("names"), py::arg("name"), py::arg("max_width"));
		a_m.def("measure_model", [](RE::FormID a_id) {
			std::optional<SPF::Engine::Catalog::Shape> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = SPF::Engine::Catalog::Measure(a_id);
			}
			if (!res) return py::object(py::none());
			return py::object(py::make_tuple(py::tuple(py::cast(res->box)), py::tuple(py::cast(res->upper)), py::cast(res->places)));
		}, py::arg("form_id"));
		a_m.def("list_placeable", []() -> py::object {
			std::optional<std::vector<SPF::Engine::Catalog::Entry>> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = SPF::Engine::Catalog::ListPlaceable();
			}
			if (!res) return py::none();
			py::list out;
			for (const auto& e : *res) {
				out.append(py::make_tuple(e.id, e.type, GameText(e.name), GameText(e.editorId), GameText(e.plugin), GameText(e.model),
					e.scripted, e.marker, e.carried, py::tuple(py::cast(e.box))));
			}
			return out;
		});
		a_m.def("keep_film", &SPF::Engine::Film::Keep, py::arg("seconds"));
		a_m.def("request_film", [](std::string a_name, double a_seconds, std::uint32_t a_frames, bool a_ahead, float a_zoom, std::uint32_t a_maxWidth) {
			return SPF::Engine::Film::Request({ std::move(a_name), a_seconds, a_frames, a_maxWidth, a_ahead, a_zoom });
		}, py::arg("name"), py::arg("seconds"), py::arg("frames"), py::arg("ahead"), py::arg("zoom"), py::arg("max_width"));
		a_m.def("player_own_move_ago", &SPF::Engine::PlayerControl::OwnMoveAgo);
		a_m.def("publish_module_texts", [](const std::string& a_json) { SPF::Runtime::RuntimeTelemetry::GetSingleton()->SetModuleTexts(a_json); });
		a_m.def("publish_agent_state", &SPF::UI::AgentTab::Publish);
		a_m.def("take_player_lines", []() {
			py::list out;
			for (const auto& line : SPF::UI::AgentChat::TakeLines()) out.append(py::make_tuple(GameText(line.text), line.aloud));
			return out;
		});
		a_m.def("control_center_show", [](bool a_open, std::string a_tab, std::string a_page) {
			auto* center = SPF::UI::ControlCenter::GetSingleton();
			center->ShowTab(std::move(a_tab), std::move(a_page));
			center->SetOpen(a_open);
		}, py::arg("open"), py::arg("tab") = "", py::arg("page") = "");
		a_m.def("control_center_state", []() {
			const auto* center = SPF::UI::ControlCenter::GetSingleton();
			return std::make_tuple(center->IsOpen(), center->CurrentTab(), SPF::UI::Localization::Get().CurrentCode());
		});

		namespace Pc = SPF::Engine::PlayerControl;
		using Released = py::call_guard<SPF::Runtime::WorkerRelease>;
		const auto valueToPy = [](const Pc::Value& a_value) -> py::object {
			if (const auto* text = std::get_if<std::string>(&a_value)) return GameText(*text);
			if (const auto* number = std::get_if<double>(&a_value)) return py::float_(*number);
			if (const auto* flag = std::get_if<bool>(&a_value)) return py::bool_(*flag);
			return py::none();
		};
		a_m.def("player_ui_state", []() -> py::object {
			std::optional<Pc::State> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = Pc::GetState();
			}
			if (!res) return py::none();
			py::dict d;
			py::list menus, buttons, topics, subtitles;
			for (const auto& name : res->menus) menus.append(GameText(name));
			for (const auto& text : res->buttons) buttons.append(GameText(text));
			for (const auto& topic : res->topics) {
				py::dict t;
				t["text"] = GameText(topic.text);
				t["topic_id"] = topic.topicId;
				t["info_id"] = topic.infoId;
				t["never_said"] = topic.neverSaid;
				topics.append(t);
			}
			for (const auto& line : res->subtitles) subtitles.append(py::make_tuple(line.speakerId, GameText(line.text)));
			d["paused"] = res->paused;
			d["menus"] = menus;
			d["message"] = res->hasMessage ? py::object(GameText(res->message)) : py::object(py::none());
			d["buttons"] = buttons;
			d["talking_to"] = res->talkingTo;
			d["speaking"] = res->speaking;
			d["topics"] = topics;
			d["subtitles"] = subtitles;
			return d;
		});
		a_m.def("player_menu_items", [](std::string a_menu) -> py::object {
			std::optional<std::vector<Pc::MenuItem>> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = Pc::GetMenuItems(std::move(a_menu));
			}
			if (!res) return py::none();
			py::list out;
			for (const auto& item : *res) {
				py::dict d;
				d["index"] = item.index;
				d["form_id"] = item.formId;
				d["name"] = GameText(item.name);
				d["count"] = item.count;
				d["is_equipped"] = item.equipped;
				d["owner_id"] = item.ownerId;
				out.append(d);
			}
			return out;
		});
		a_m.def("player_menu_value", [valueToPy](std::string a_menu, std::string a_path) {
			Pc::Value res;
			{
				SPF::Runtime::WorkerRelease release;
				res = Pc::GetMenuValue(std::move(a_menu), std::move(a_path));
			}
			return valueToPy(res);
		});
		a_m.def("player_menu_invoke", [valueToPy](std::string a_menu, std::string a_path, std::vector<Pc::Arg> a_args) {
			Pc::Value res;
			{
				SPF::Runtime::WorkerRelease release;
				res = Pc::InvokeMenu(std::move(a_menu), std::move(a_path), std::move(a_args));
			}
			return valueToPy(res);
		});
		a_m.def("player_menu_set", &Pc::SetMenuValue, Released());
		a_m.def("player_menu_call", &Pc::CallMenu, Released());
		a_m.def("player_menu_select", &Pc::SelectMenuItem, Released());
		a_m.def("player_show_menu", &Pc::ShowMenu, Released());
		namespace Facts = SPF::Engine::WorldFacts;
		a_m.def("get_relations", [](std::uint32_t a_actor) -> py::object {
			std::optional<std::vector<Facts::Relation>> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = Facts::GetRelations(a_actor);
			}
			if (!res) return py::none();
			py::list out;
			for (const auto& relation : *res) {
				py::dict d;
				d["base_form_id"] = relation.npcId;
				d["kind"] = GameText(relation.kind);
				d["is_family"] = relation.family;
				d["rank"] = relation.rank;
				out.append(std::move(d));
			}
			return out;
		});
		const auto vendorToPy = [](const Facts::Vendor& a_vendor) {
			py::dict d;
			d["faction_form_id"] = a_vendor.factionId;
			d["chest_id"] = a_vendor.chestId;
			d["opens"] = a_vendor.opens;
			d["closes"] = a_vendor.closes;
			d["buys_stolen"] = a_vendor.buysStolen;
			d["chest_cell_id"] = a_vendor.chestCellId;
			return d;
		};
		a_m.def("get_vendor", [vendorToPy](std::uint32_t a_actor) -> py::object {
			std::optional<Facts::Vendor> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = Facts::GetVendor(a_actor);
			}
			return res ? py::object(vendorToPy(*res)) : py::none();
		});
		a_m.def("list_vendors", [vendorToPy]() -> py::object {
			std::optional<std::vector<Facts::Vendor>> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = Facts::ListVendors();
			}
			if (!res) return py::none();
			py::list out;
			for (const auto& one : *res) out.append(vendorToPy(one));
			return out;
		});
		a_m.def("vendor_takes", &Facts::VendorTakes, Released());
		a_m.def("get_combat_group", &Facts::GetCombatGroup, Released());
		a_m.def("get_ground_height", &Facts::GetGroundHeight, Released());
		a_m.def("get_setting", [](const std::string& a_name, bool a_ini) -> py::object {
			Facts::Setting res;
			{
				SPF::Runtime::WorkerRelease release;
				res = Facts::GetSetting(a_name, a_ini);
			}
			if (const auto* flag = std::get_if<bool>(&res)) return py::bool_(*flag);
			if (const auto* number = std::get_if<double>(&res)) return py::float_(*number);
			if (const auto* text = std::get_if<std::string>(&res)) return GameText(*text);
			return py::none();
		});
		a_m.def("set_game_setting", &Facts::SetGameSetting, Released());
		a_m.def("save_game", &Facts::SaveGame, Released());
		a_m.def("load_game", &Facts::LoadGame, Released());
		a_m.def("run_console", &Facts::RunConsole, Released());
		const auto stolenToPy = [](const std::optional<std::vector<SPF::Engine::StolenItems::Item>>& a_items) -> py::object {
			if (!a_items) return py::none();
			py::list out;
			for (const auto& item : *a_items) {
				py::dict d;
				d["form_id"] = item.formId;
				d["name"] = GameText(item.name);
				d["count"] = item.count;
				d["worn"] = item.worn;
				d["value"] = item.value;
				d["owner_form_id"] = item.ownerId;
				out.append(std::move(d));
			}
			return out;
		};
		a_m.def("get_stolen_items", [stolenToPy](std::uint32_t a_holder) {
			std::optional<std::vector<SPF::Engine::StolenItems::Item>> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = SPF::Engine::StolenItems::Get(a_holder);
			}
			return stolenToPy(res);
		});
		a_m.def("give_back_stolen", [stolenToPy](std::uint32_t a_holder, std::uint32_t a_owner, std::uint32_t a_to) {
			std::optional<std::vector<SPF::Engine::StolenItems::Item>> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = SPF::Engine::StolenItems::GiveBack(a_holder, a_owner, a_to);
			}
			return stolenToPy(res);
		});
		a_m.def("move_item", &SPF::Engine::ItemMoves::Move, Released());
		a_m.def("drop_item", &SPF::Engine::ItemMoves::Drop, Released());
		a_m.def("show_subtitle", &SPF::Engine::Subtitles::Show, Released());
		a_m.def("show_subtitle_as", &SPF::Engine::Subtitles::ShowAs, Released());
		a_m.def("hide_subtitle_as", &SPF::Engine::Subtitles::HideNamed, Released());
		a_m.def("quiet_npcs", &SPF::Engine::QuietNpcs::Set, Released());
		a_m.def("speech_speak", &SPF::Engine::Speech::Speak, Released());
		a_m.def("speech_stage", [](std::uint64_t a_line) { return static_cast<int>(SPF::Engine::Speech::StageOf(a_line)); }, Released());
		a_m.def("speech_stop", &SPF::Engine::Speech::Silence, Released());
		a_m.def("speech_voices", []() {
			std::vector<SPF::Engine::Speech::Voice> voices;
			{
				SPF::Runtime::WorkerRelease release;
				voices = SPF::Engine::Speech::Voices(true);
			}
			py::list out;
			for (const auto& v : voices) out.append(py::make_tuple(GameText(v.id), GameText(v.name), v.language, v.usual));
			return out;
		});
		a_m.def("ask_question", &SPF::Engine::Question::Show, Released());
		a_m.def("player_open_container", &Pc::OpenContainer, Released());
		a_m.def("player_open_barter", &Pc::OpenBarter, Released());
		namespace View = SPF::Engine::PlayerView;
		a_m.def("player_look", &View::Look, Released());
		a_m.def("player_hold_look", &View::Hold, Released());
		a_m.def("player_held_look", &View::Held);
		a_m.def("player_view", &View::SetFirstPerson, Released());
		a_m.def("cast_rays", [](const std::vector<std::array<float, 6>>& a_rays, int a_layer) -> py::object {
			std::vector<View::Ray> rays;
			for (const auto& r : a_rays) rays.push_back({ { r[0], r[1], r[2] }, { r[3], r[4], r[5] } });
			std::optional<std::vector<View::Hit>> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = View::CastRays(std::move(rays), a_layer);
			}
			if (!res) return py::none();
			py::list out;
			for (const auto& h : *res) {
				py::dict d;
				d["hit"] = h.hit;
				d["pos"] = PointToDict(h.pos);
				d["normal"] = PointToDict(h.normal);
				d["distance"] = h.distance;
				d["ref_id"] = h.refId;
				d["layer"] = h.layer;
				out.append(d);
			}
			return out;
		});
		a_m.def("find_overlaps", [](RE::FormID a_ref, std::array<float, 3> a_center, float a_radius, const std::vector<std::array<float, 7>>& a_capsules, std::vector<RE::FormID> a_ignore, float a_minDepth) -> py::object {
			namespace Shapes = SPF::Engine::Shapes;
			namespace Overlap = SPF::Engine::Overlap;
			std::optional<Shapes::Result> res;
			{
				SPF::Runtime::WorkerRelease release;
				if (a_capsules.empty()) {
					res = Shapes::Find(a_ref, { a_center[0], a_center[1], a_center[2] }, a_radius, a_minDepth);
				} else {
					std::vector<Overlap::Piece> capsules;
					for (const auto& c : a_capsules) capsules.push_back(Overlap::MakeCapsule({ c[0], c[1], c[2] }, { c[3], c[4], c[5] }, c[6]));
					res = Shapes::FindInCapsules(std::move(capsules), std::move(a_ignore), a_minDepth);
				}
			}
			if (!res) return py::none();
			const auto point = [](const Overlap::Vec& v) {
				return PointToDict({ static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z) });
			};
			py::list found;
			for (const auto& f : res->found) {
				const bool met = f.meeting.count > 0;
				py::dict   d;
				d["one"] = f.one;
				d["part"] = f.part;
				d["two"] = f.two;
				d["depth"] = f.meeting.depth;
				d["share"] = f.share;
				d["twins"] = f.twins;
				d["pos"] = point(f.meeting.pos);
				d["low"] = point(met ? f.meeting.where.low : Overlap::Vec{});
				d["high"] = point(met ? f.meeting.where.high : Overlap::Vec{});
				found.append(d);
			}
			py::dict out;
			out["found"] = found;
			out["unread"] = res->unread;
			return out;
		});
		namespace Light = SPF::Engine::Highlight;
		a_m.def("highlight", &Light::Paint, Released());
		a_m.def("highlight_frame", [](std::array<float, 3> a_low, std::array<float, 3> a_high, std::string a_label, std::array<float, 3> a_color, float a_seconds) {
			Light::AddFrame({ { a_low[0], a_low[1], a_low[2] }, { a_high[0], a_high[1], a_high[2] }, std::move(a_label), a_color }, a_seconds);
		});
		a_m.def("highlight_clear", &Light::Clear);
		a_m.def("player_marks", [](std::vector<RE::FormID> a_refs) -> py::object {
			std::optional<std::vector<View::Mark>> res;
			{
				SPF::Runtime::WorkerRelease release;
				res = View::GetMarks(std::move(a_refs));
			}
			if (!res) return py::none();
			py::list out;
			for (const auto& m : *res) {
				py::dict d;
				d["ref_id"] = m.refId;
				d["pos"] = PointToDict(m.pos);
				d["x"] = m.x;
				d["y"] = m.y;
				d["distance"] = m.distance;
				d["on_screen"] = m.onScreen;
				d["visible"] = m.visible;
				d["behind"] = m.behind;
				out.append(d);
			}
			return out;
		});
		a_m.def("player_game_speed", &Pc::SetGameSpeed, Released());
		a_m.def("player_control_key", &Pc::GetControlKey, Released());
		a_m.def("find_door_route", [](std::uint32_t a_from, std::uint32_t a_to) -> py::object {
			std::optional<std::vector<RE::FormID>> route;
			{
				SPF::Runtime::WorkerRelease release;
				route = Pc::FindDoorRoute(a_from, a_to);
			}
			return route ? py::cast(*route) : py::none();
		});
		a_m.def("player_hold_key", &Pc::HoldKey, Released());

		a_m.def("play_idle", &SPF::Engine::GameApi::PlayIdle,
			py::arg("actor_id"), py::arg("idle_id"), py::arg("target_ref_id") = 0);
		a_m.def("stop_current_idle", &SPF::Engine::GameApi::StopCurrentIdle,
			py::arg("actor_id"), py::arg("force") = true);
		a_m.def("clear_furniture", &SPF::Engine::GameApi::ClearFurniture,
			py::arg("actor_id"));
		a_m.def("interrupt_cast", &SPF::Engine::GameApi::InterruptCast,
			py::arg("actor_id"), py::arg("restore_magicka") = false);
		a_m.def("knock_explosion", &SPF::Engine::GameApi::KnockExplosion,
			py::arg("actor_id"), py::arg("x"), py::arg("y"), py::arg("z"), py::arg("magnitude") = 1.0f);
		a_m.def("knock_paralyze", &SPF::Engine::GameApi::KnockParalyze,
			py::arg("actor_id"));
		a_m.def("create_detection_event", &SPF::Engine::GameApi::CreateDetectionEvent,
			py::arg("actor_id"), py::arg("x"), py::arg("y"), py::arg("z"),
			py::arg("sound_level") = 50, py::arg("source_ref_id") = 0);
		a_m.def("kill_actor", &SPF::Engine::GameApi::KillActor,
			py::arg("actor_id"));
		a_m.def("resurrect_actor", &SPF::Engine::GameApi::ResurrectActor,
			py::arg("actor_id"), py::arg("reset_inventory") = false, py::arg("attach_3d") = true);
		a_m.def("add_perk", &SPF::Engine::GameApi::AddPerk,
			py::arg("actor_id"), py::arg("perk_id"), py::arg("rank") = 0);
		a_m.def("remove_perk", &SPF::Engine::GameApi::RemovePerk,
			py::arg("actor_id"), py::arg("perk_id"));
		a_m.def("add_shout", &SPF::Engine::GameApi::AddShout,
			py::arg("actor_id"), py::arg("shout_id"));
		a_m.def("unlock_word", &SPF::Engine::GameApi::UnlockWord,
			py::arg("actor_id"), py::arg("word_id"));
		a_m.def("set_default_outfit", &SPF::Engine::GameApi::SetDefaultOutfit,
			py::arg("actor_id"), py::arg("outfit_id"), py::arg("update_3d") = true);
		a_m.def("reset_inventory", &SPF::Engine::GameApi::ResetInventory,
			py::arg("actor_id"), py::arg("leveled_only") = false);
		a_m.def("end_dialogue", &SPF::Engine::GameApi::EndDialogue,
			py::arg("actor_id"));
		a_m.def("mod_crime_gold", &SPF::Engine::GameApi::ModCrimeGold,
			py::arg("faction_id"), py::arg("amount"), py::arg("violent") = false);
		a_m.def("set_crime_gold", &SPF::Engine::GameApi::SetCrimeGold,
			py::arg("faction_id"), py::arg("gold"), py::arg("violent") = false);
		a_m.def("clear_all_crime_gold", &SPF::Engine::GameApi::ClearAllCrimeGold,
			py::arg("faction_id") = 0);
		a_m.def("player_pay_crime_gold", &SPF::Engine::GameApi::PlayerPayCrimeGold,
			py::arg("faction_id"), py::arg("remove_stolen") = true, py::arg("go_to_jail") = false);
		a_m.def("send_player_to_jail", &SPF::Engine::GameApi::SendPlayerToJail,
			py::arg("faction_id"), py::arg("remove_inventory") = true, py::arg("real_jail") = true);
		a_m.def("set_faction_ally", &SPF::Engine::GameApi::SetFactionAlly,
			py::arg("faction_a_id"), py::arg("faction_b_id"),
			py::arg("self_friend") = false, py::arg("other_friend") = false);
		a_m.def("set_faction_enemy", &SPF::Engine::GameApi::SetFactionEnemy,
			py::arg("faction_a_id"), py::arg("faction_b_id"),
			py::arg("self_neutral") = false, py::arg("other_neutral") = false);
		a_m.def("steal_alarm", &SPF::Engine::GameApi::StealAlarm,
			py::arg("thief_id"), py::arg("ref_id"), py::arg("item_id"),
			py::arg("num") = 1, py::arg("total") = 1, py::arg("owner_id") = 0, py::arg("allow_warning") = true);
		a_m.def("trespass_alarm", &SPF::Engine::GameApi::TrespassAlarm,
			py::arg("trespasser_id"), py::arg("ref_id"), py::arg("ownership_id") = 0, py::arg("crime") = -1);
		a_m.def("clear_quest_alias", &SPF::Engine::GameApi::ClearQuestAlias,
			py::arg("quest_id"), py::arg("alias_id") = 0, py::arg("alias_name") = "");
		a_m.def("activate_ref", &SPF::Engine::GameApi::ActivateRef,
			py::arg("ref_id"), py::arg("activator_id"), py::arg("default_processing_only") = false);
		a_m.def("set_lock", &SPF::Engine::GameApi::SetLock,
			py::arg("ref_id"), py::arg("locked"), py::arg("lock_level") = -1);
		a_m.def("set_ref_owner", &SPF::Engine::GameApi::SetRefOwner,
			py::arg("ref_id"), py::arg("owner_form_id") = 0);
		a_m.def("set_ref_collision", &SPF::Engine::GameApi::SetRefCollision,
			py::arg("ref_id"), py::arg("enabled") = true);
		a_m.def("set_ref_display_name", &SPF::Engine::GameApi::SetRefDisplayName,
			py::arg("ref_id"), py::arg("name"), py::arg("force") = true);
		a_m.def("move_to_nearest_navmesh", &SPF::Engine::GameApi::MoveToNearestNavmesh,
			py::arg("ref_id"), py::arg("min_offset") = 0.0f);
		a_m.def("play_ref_animation", &SPF::Engine::GameApi::PlayRefAnimation,
			py::arg("ref_id"), py::arg("from_seq"), py::arg("to_seq"));
		a_m.def("apply_effect_shader", &SPF::Engine::GameApi::ApplyEffectShader,
			py::arg("ref_id"), py::arg("shader_id"), py::arg("duration") = -1.0f);
		a_m.def("apply_art_object", &SPF::Engine::GameApi::ApplyArtObject,
			py::arg("ref_id"), py::arg("art_id"), py::arg("duration") = -1.0f);
		a_m.def("add_form_to_list", &SPF::Engine::GameApi::AddFormToList,
			py::arg("list_id"), py::arg("form_id"));
		a_m.def("play_sound", &SPF::Engine::GameApi::PlaySound,
			py::arg("sound_form_id"), py::arg("actor_id") = 0);
		a_m.def("add_skill_experience", &SPF::Engine::GameApi::AddSkillExperience,
			py::arg("skill_name"), py::arg("amount"));
		a_m.def("set_god_mode", &SPF::Engine::GameApi::SetGodMode,
			py::arg("enabled") = true);
		a_m.def("set_player_ai_driven", &SPF::Engine::GameApi::SetPlayerAiDriven,
			py::arg("enabled") = true);
	}
}

namespace SPF::Runtime
{
	std::function<py::object()> BatchRefDetails(std::uint32_t a_refId)
	{
		auto snap = Engine::GameApi::GetRefDetails(a_refId);
		return [snap = std::move(snap)]() -> py::object { return (snap && snap->valid) ? py::object(RefDetailsToDict(*snap)) : py::none(); };
	}

	std::function<py::object()> BatchAiState(std::uint32_t a_actorId)
	{
		auto state = Engine::NpcControl::GetSingleton()->GetAiState(a_actorId);
		return [a_actorId, state = std::move(state)]() -> py::object { return state ? py::object(AiStateToDict(a_actorId, *state)) : py::none(); };
	}
}
