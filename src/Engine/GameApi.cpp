#include "GameApiShared.h"
#include "Engine/FormJournal.h"
#include "Engine/GameThreadDispatcher.h"
#include "Engine/ObjectHandle.h"
#include "Engine/SaveRules.h"

namespace SPF::Engine
{
	using namespace Shared;

	namespace
	{
		// Vanilla Papyrus SetPosition/SetAngle/MoveTo require CanBeMoved() and reject dead Player.
		bool CanMoveReference(RE::TESObjectREFR* a_refr)
		{
			if (!a_refr || a_refr->IsDeleted() || !a_refr->CanBeMoved()) {
				return false;
			}
			if (a_refr->IsPlayerRef()) {
				if (const auto* pc = a_refr->As<RE::Actor>(); pc && pc->IsDead()) {
					return false;
				}
			}
			return true;
		}

		// The game makes a base of its own for each NPC of a leveled list and throws it away with that
		// NPC: after a load the id belongs to somebody else, and a second NPC made from it crashes the
		// game. The NPC it was made from serves instead; nullptr when there is none. Clones are kept.
		RE::TESBoundObject* LastingBase(RE::TESBoundObject* a_base)
		{
			auto* npc = a_base ? a_base->As<RE::TESNPC>() : nullptr;
			if (!npc || !SaveRules::IsDynamicId(npc->GetFormID())) return a_base;
			for (int i = 0; npc && i < 8; ++i) {
				if (!SaveRules::IsDynamicId(npc->GetFormID()) || FormJournal::GetSingleton()->KeyForForm(npc).starts_with("clone:")) return npc;
				npc = npc->baseTemplateForm ? npc->baseTemplateForm->As<RE::TESNPC>() : nullptr;
			}
			logger::warn("[PlaceAtMe] 0x{:08X} is a temporary base of one NPC and cannot be used for another", a_base->GetFormID());
			return nullptr;
		}

		// Invokes TESObjectREFR::MoveTo_Impl (private in CommonLibSSE-NG TESObjectREFR.h; same SE+AE
		// relocation ID used in TESObjectREFR.cpp:1129) so 3D, Havok, heading, camera, and cell
		// transitions are updated atomically like vanilla Papyrus SetPosition/SetAngle/MoveTo.
		void MoveRefToImpl(
			RE::TESObjectREFR*         a_refr,
			const RE::ObjectRefHandle& a_targetHandle,
			RE::TESObjectCELL*         a_cell,
			RE::TESWorldSpace*         a_worldspace,
			const RE::NiPoint3&        a_pos,
			const RE::NiPoint3&        a_angle)
		{
			using func_t = void (*)(
				RE::TESObjectREFR*,
				const RE::ObjectRefHandle&,
				RE::TESObjectCELL*,
				RE::TESWorldSpace*,
				const RE::NiPoint3&,
				const RE::NiPoint3&);
			static REL::Relocation<func_t> func{ RELOCATION_ID(56227, 56626) };
			func(a_refr, a_targetHandle, a_cell, a_worldspace, a_pos, a_angle);
		}
	}

	std::optional<std::vector<NearbyRefSnapshot>> GameApi::GetReferencesInRange(
		RE::FormID  a_originId,
		float       a_radius,
		std::size_t a_maxResults,
		bool        a_actorsOnly,
		std::vector<std::uint8_t> a_baseFormTypes,
		bool        a_includeDisabled)
	{
		const float       radius = std::clamp(std::isfinite(a_radius) ? a_radius : 1024.0f, 1.0f, 16384.0f);
		const std::size_t maxResults = std::clamp<std::size_t>(a_maxResults, 1, 256);

		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<std::vector<NearbyRefSnapshot>>(
			"GetReferencesInRange",
			[a_originId, radius, maxResults, a_actorsOnly, a_includeDisabled, types = std::move(a_baseFormTypes)]() -> std::vector<NearbyRefSnapshot> {
				std::vector<NearbyRefSnapshot> out;
				auto* tes = RE::TES::GetSingleton();
				auto* origin = ObjectHandle::ResolveRefrByIdOnGameThread(a_originId);
				if (!tes || !origin) return out;

				const auto originPos = origin->GetPosition();
				std::vector<std::pair<float, RE::TESObjectREFR*>> hits;
				tes->ForEachReferenceInRange(origin, radius, [&](RE::TESObjectREFR* a_ref) {
					if (!a_ref || a_ref == origin || a_ref->IsDeleted()) {
						return RE::BSContainer::ForEachResult::kContinue;
					}
					if (!a_includeDisabled && a_ref->IsDisabled()) {  // not in the world, e.g. quest NPCs before their quest
						return RE::BSContainer::ForEachResult::kContinue;
					}
					const auto* actor = a_ref->As<RE::Actor>();
					if (a_actorsOnly && !actor) {
						return RE::BSContainer::ForEachResult::kContinue;
					}
					if (!types.empty()) {  // filter before the 256 cap: towns have thousands of refs
						const auto* base = a_ref->GetBaseObject();
						if (!base || std::ranges::find(types, static_cast<std::uint8_t>(base->GetFormType())) == types.end()) {
							return RE::BSContainer::ForEachResult::kContinue;
						}
					}

					const auto pos = a_ref->GetPosition();
					const float dist = originPos.GetDistance(pos);
					if (dist > radius) {
						return RE::BSContainer::ForEachResult::kContinue;
					}

					// No early stop: the engine visits refs in arbitrary order, so stopping after N hits
					// could drop the nearest ones. Collect cheap (distance, ref) pairs, build snapshots
					// only for the nearest maxResults below.
					hits.emplace_back(dist, a_ref);
					return RE::BSContainer::ForEachResult::kContinue;
				});

				const auto byDist = [](const auto& a, const auto& b) { return a.first < b.first; };
				const std::size_t keep = std::min(hits.size(), maxResults);
				std::partial_sort(hits.begin(), hits.begin() + keep, hits.end(), byDist);
				out.reserve(keep);
				for (std::size_t i = 0; i < keep; ++i) {
					out.push_back(BuildNearbyRefSnapshot(hits[i].second, hits[i].first));
				}
				return out;
			});
	}

	std::optional<std::vector<ProjectileSnapshot>> GameApi::GetProjectiles(RE::FormID a_shooterId, std::uint32_t a_maxResults)
	{
		const std::uint32_t maxResults = std::clamp<std::uint32_t>(a_maxResults, 1, 128);
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<std::vector<ProjectileSnapshot>>(
			"GetProjectiles",
			[a_shooterId, maxResults]() -> std::vector<ProjectileSnapshot> {
				std::vector<ProjectileSnapshot> out;
				auto* mgr = RE::Projectile::Manager::GetSingleton();
				if (!mgr) {
					return out;
				}
				RE::BSSpinLockGuard lk(mgr->projectileLock);
				auto visit = [&](const RE::BSTArray<RE::ProjectileHandle>& a_list) {
					for (const auto& handle : a_list) {
						if (out.size() >= maxResults) {
							return;
						}
						const auto proj = handle.get();
						if (!proj || proj->IsDeleted()) {
							continue;
						}
						auto& rt = proj->GetProjectileRuntimeData();
						const auto shooter = rt.shooter.get();
						const RE::FormID shooterId = shooter ? shooter->GetFormID() : 0;
						if (a_shooterId != 0 && shooterId != a_shooterId) {
							continue;
						}
						ProjectileSnapshot s;
						s.refId = proj->GetFormID();
						if (const auto* base = proj->GetBaseObject()) {
							s.baseId = base->GetFormID();
						}
						s.shooterId = shooterId;
						switch (proj->GetFormType()) {
						case RE::FormType::ProjectileMissile: s.kind = "missile"; break;
						case RE::FormType::ProjectileArrow: s.kind = "arrow"; break;
						case RE::FormType::ProjectileGrenade: s.kind = "grenade"; break;
						case RE::FormType::ProjectileBeam: s.kind = "beam"; break;
						case RE::FormType::ProjectileFlame: s.kind = "flame"; break;
						case RE::FormType::ProjectileCone: s.kind = "cone"; break;
						case RE::FormType::ProjectileBarrier: s.kind = "barrier"; break;
						default: s.kind = "other"; break;
						}
						const auto p = proj->GetPosition();
						s.pos[0] = p.x;
						s.pos[1] = p.y;
						s.pos[2] = p.z;
						s.velocity[0] = rt.linearVelocity.x;
						s.velocity[1] = rt.linearVelocity.y;
						s.velocity[2] = rt.linearVelocity.z;
						s.livingTime = rt.livingTime;
						s.distanceMoved = rt.distanceMoved;
						for (const auto* impact : rt.impacts) {
							if (!impact) {
								continue;
							}
							s.hasImpact = true;
							s.impactPos[0] = impact->desiredTargetLoc.x;
							s.impactPos[1] = impact->desiredTargetLoc.y;
							s.impactPos[2] = impact->desiredTargetLoc.z;
							if (const auto hit = impact->collidee.get()) {
								s.impactRefId = hit->GetFormID();
							}
							break;
						}
						out.push_back(std::move(s));
					}
				};
				visit(mgr->unlimited);
				visit(mgr->limited);
				visit(mgr->pending);
				return out;
			});
	}

	std::optional<CameraSnapshot> GameApi::GetCamera()
	{
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<CameraSnapshot>(
			"GetCamera",
			[]() -> CameraSnapshot {
				CameraSnapshot out;
				auto* cam = RE::PlayerCamera::GetSingleton();
				if (!cam || !cam->cameraRoot) {
					return out;
				}
				const auto& w = cam->cameraRoot->world;
				out.pos[0] = w.translate.x;
				out.pos[1] = w.translate.y;
				out.pos[2] = w.translate.z;
				// The camera looks along the local +Y axis: column 1 of the world rotation.
				out.forward[0] = w.rotate.entry[0][1];
				out.forward[1] = w.rotate.entry[1][1];
				out.forward[2] = w.rotate.entry[2][1];
				out.firstPerson = cam->IsInFirstPerson();
				out.valid = true;
				return out;
			});
	}

	std::optional<NearbyRefSnapshot> GameApi::GetCrosshairRef()
	{
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<NearbyRefSnapshot>(
			"GetCrosshairRef",
			[]() -> NearbyRefSnapshot {
				auto* pick = RE::CrosshairPickData::GetSingleton();
				if (!pick) {
					return NearbyRefSnapshot{};
				}

				auto refPtr = pick->GetActiveTarget().get();
#if defined(EXCLUSIVE_SKYRIM_FLAT)
				if (!refPtr) {
					refPtr = pick->targetActor.get();
				}
#endif
				if (!refPtr || refPtr->IsDeleted()) {
					return NearbyRefSnapshot{};
				}

				float dist = 0.0f;
				if (const auto* player = RE::PlayerCharacter::GetSingleton(); player) {
					dist = player->GetPosition().GetDistance(refPtr->GetPosition());
				}
				return BuildNearbyRefSnapshot(refPtr.get(), dist);
			});
	}

	std::optional<WorldSnapshot> GameApi::GetWorldSnapshot()
	{
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<WorldSnapshot>(
			"GetWorldSnapshot",
			[]() -> WorldSnapshot {
				WorldSnapshot out;
				out.valid = true;
				if (auto* cal = RE::Calendar::GetSingleton(); cal) {
					out.gameHour = cal->GetHour();
					out.daysPassed = cal->GetDaysPassed();
					out.timeScale = cal->GetTimescale();
				}
				if (auto* sky = RE::Sky::GetSingleton(); sky && sky->currentWeather) {
					out.weatherFormId = sky->currentWeather->GetFormID();
					out.weatherKind = WeatherKind(sky->currentWeather);
					if (const char* ed = sky->currentWeather->GetFormEditorID(); ed) {
						out.weatherEditorId = ed;
					}
				}
				if (auto* player = RE::PlayerCharacter::GetSingleton(); player) {
					if (auto* cell = player->GetParentCell(); cell) {
						out.cellFormId = cell->GetFormID();
						if (const char* cn = cell->GetName(); cn) out.cellName = cn;
						out.isInterior = cell->IsInteriorCell();
						if (const auto* owner = cell->GetOwner(); owner) out.cellOwnerFormId = owner->GetFormID();
					}
					if (auto* ws = player->GetWorldspace(); ws) {
						out.worldspaceFormId = ws->GetFormID();
						if (const char* wn = ws->GetName(); wn) out.worldspaceName = wn;
					}
					if (const auto* loc = player->GetCurrentLocation(); loc) {
						out.locationFormId = loc->GetFormID();
						if (const char* nm = loc->GetFullName(); nm) out.locationName = nm;
					}
				}
				return out;
			});
	}

	bool GameApi::ShowNotification(std::string a_text)
	{
		if (a_text.empty()) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"ShowNotification",
			[text = std::move(a_text)]() {
				RE::SendHUDMessage::ShowHUDMessage(text.c_str());
			});
	}

	bool GameApi::PrintConsole(std::string a_text)
	{
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"PrintConsole",
			[text = std::move(a_text)]() {
				if (auto* console = RE::ConsoleLog::GetSingleton(); console) {
					console->Print("%s", text.c_str());
				}
			},
			false);
	}

	std::optional<NearbyRefSnapshot> GameApi::PlaceAtMe(
		RE::FormID a_anchorId,
		RE::FormID a_baseFormId,
		bool       a_forcePersist,
		bool       a_initiallyDisabled)
	{
		if (a_anchorId == 0 || a_baseFormId == 0) return std::nullopt;
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<NearbyRefSnapshot>(
			"PlaceAtMe",
			[a_anchorId, a_baseFormId, a_forcePersist, a_initiallyDisabled]() -> NearbyRefSnapshot {
				auto* anchor = ObjectHandle::ResolveRefrByIdOnGameThread(a_anchorId);
				auto* baseForm = ObjectHandle::ResolveFormByIdOnGameThread(a_baseFormId);
				if (!anchor || (!anchor->GetParentCell() && !anchor->GetWorldspace()) || !baseForm || baseForm->IsDeleted()) {
					return NearbyRefSnapshot{};
				}
				// Vanilla ObjectReference.PlaceAtMe resolves TESLevCharacter/TESLevItem lists
				// before spawning and skips Disable() on Hazards.
				RE::TESBoundObject* boundObj = nullptr;
				RE::TESLeveledList* lvl = nullptr;
				if (auto* lnpc = baseForm->As<RE::TESLevCharacter>(); lnpc) {
					lvl = lnpc;
				} else if (auto* litem = baseForm->As<RE::TESLevItem>(); litem) {
					lvl = litem;
				}
				if (lvl) {
					std::uint16_t level = 1;
					if (auto* pc = RE::PlayerCharacter::GetSingleton(); pc) {
						level = pc->GetLevel();
					}
					RE::BSScrapArray<RE::CALCED_OBJECT> calced;
					lvl->CalculateCurrentFormList(level, 1, calced, 0, true);
					for (const auto& obj : calced) {
						if (auto* b = obj.form ? obj.form->As<RE::TESBoundObject>() : nullptr; b && !b->IsDeleted()) {
							boundObj = b;
							break;
						}
					}
				} else {
					boundObj = LastingBase(baseForm->As<RE::TESBoundObject>());
				}
				if (!boundObj) {
					return NearbyRefSnapshot{};
				}
				auto spawned = anchor->PlaceObjectAtMe(boundObj, a_forcePersist);
				if (spawned && spawned->IsDeleted()) {
					// Now and then the game hands out a reference it has already given up.
					spawned = anchor->PlaceObjectAtMe(boundObj, a_forcePersist);
				}
				if (!spawned || spawned->IsDeleted()) {
					logger::warn("[GameApi] The game placed nothing for {:08X} at {:08X}{}", a_baseFormId, a_anchorId,
						spawned ? " (already deleted)" : "");
					return NearbyRefSnapshot{};
				}
				if (a_initiallyDisabled) {
					const auto* spawnedBase = spawned->GetBaseObject();
					if (!spawnedBase || !spawnedBase->Is(RE::FormType::Hazard)) {
						spawned->Disable();
					}
				}
				float dist = 0.0f;
				if (const auto* player = RE::PlayerCharacter::GetSingleton(); player) {
					dist = player->GetPosition().GetDistance(spawned->GetPosition());
				}
				return BuildNearbyRefSnapshot(spawned.get(), dist);
			});
	}

	bool GameApi::SetPosition(RE::FormID a_refId, float a_x, float a_y, float a_z)
	{
		if (a_refId == 0 || !std::isfinite(a_x) || !std::isfinite(a_y) || !std::isfinite(a_z)) {
			return false;
		}
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetPosition",
			[a_refId, a_x, a_y, a_z]() {
				auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
				if (!CanMoveReference(refr)) return;
				MoveRefToImpl(
					refr,
					RE::ObjectRefHandle{},
					refr->GetParentCell(),
					refr->GetWorldspace(),
					RE::NiPoint3{ a_x, a_y, a_z },
					refr->data.angle);
			});
	}

	bool GameApi::SetAngle(RE::FormID a_refId, float a_x, float a_y, float a_z)
	{
		if (a_refId == 0 || !std::isfinite(a_x) || !std::isfinite(a_y) || !std::isfinite(a_z)) {
			return false;
		}
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetAngle",
			[a_refId, a_x, a_y, a_z]() {
				auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
				if (!CanMoveReference(refr)) return;
				// Angles stay in radians (SPF contract), routed through MoveTo_Impl so 3D, Havok,
				// actor heading, and player camera rotate cleanly.
				MoveRefToImpl(
					refr,
					RE::ObjectRefHandle{},
					refr->GetParentCell(),
					refr->GetWorldspace(),
					refr->GetPosition(),
					RE::NiPoint3{ a_x, a_y, a_z });
			});
	}

	bool GameApi::MoveTo(
		RE::FormID a_refId,
		RE::FormID a_targetRefId,
		float      a_offsetX,
		float      a_offsetY,
		float      a_offsetZ)
	{
		if (a_refId == 0 || a_targetRefId == 0 ||
			!std::isfinite(a_offsetX) || !std::isfinite(a_offsetY) || !std::isfinite(a_offsetZ)) {
			return false;
		}
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"MoveTo",
			[a_refId, a_targetRefId, a_offsetX, a_offsetY, a_offsetZ]() {
				auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
				auto* target = ObjectHandle::ResolveRefrByIdOnGameThread(a_targetRefId);
				if (!CanMoveReference(refr) || !target || target->IsDeleted()) return;
				const auto pos = target->GetPosition() + RE::NiPoint3{ a_offsetX, a_offsetY, a_offsetZ };
				MoveRefToImpl(
					refr,
					target->GetHandle(),
					target->GetParentCell(),
					target->GetWorldspace(),
					pos,
					target->data.angle);
			});
	}

	bool GameApi::SetScale(RE::FormID a_refId, float a_scale)
	{
		if (a_refId == 0 || !std::isfinite(a_scale) || a_scale <= 0.0f) {
			return false;
		}
		const float clamped = std::clamp(a_scale, 0.05f, 10.0f);
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetScale",
			[a_refId, clamped]() {
				if (auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
					refr && !refr->IsDeleted()) {
					refr->SetScale(clamped);
				}
			});
	}

	bool GameApi::SetDisabled(RE::FormID a_refId, bool a_disabled)
	{
		if (a_refId == 0 || a_refId == 0x14) {
			return false;
		}
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetDisabled",
			[a_refId, a_disabled]() {
				if (auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
					refr && !refr->IsDeleted()) {
					if (a_disabled) {
						refr->Disable();
					} else {
						refr->Enable(false);
					}
				}
			});
	}

	namespace
	{
		using Clock = std::chrono::steady_clock;

		struct Doomed
		{
			RE::ObjectRefHandle ref;
			Clock::time_point   asked;
			Clock::time_point   hidden;
			bool                isHidden;
		};
		std::vector<Doomed> g_doomed;  // game thread only
		std::atomic<bool>   g_anyDoomed{ false };

		void DeleteDoomed()
		{
			const auto now = Clock::now();
			std::erase_if(g_doomed, [now](Doomed& a_it) {
				const auto ref = a_it.ref.get();
				if (!ref || ref->IsDeleted()) return true;
				if (!a_it.isHidden) {
					const auto* cell = ref->GetParentCell();
					const bool  loading = cell && cell->IsAttached() && !ref->IsDisabled() && !ref->Is3DLoaded();
					if (loading && now - a_it.asked < std::chrono::seconds(3)) return false;
					ref->Disable();
					a_it.isHidden = true;
					a_it.hidden = now;
					return false;
				}
				if (now - a_it.hidden < std::chrono::milliseconds(500)) return false;
				ref->SetDelete(true);
				return true;
			});
			g_anyDoomed = !g_doomed.empty();
		}
	}

	void GameApi::ForgetSession()
	{
		g_doomed.clear();
		g_anyDoomed = false;
		RestoreBasePerks();
	}

	bool GameApi::DeleteReference(RE::FormID a_refId)
	{
		if (a_refId == 0 || a_refId == 0x14) {
			return false;
		}
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"DeleteReference",
			[a_refId]() {
				auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
				if (!refr || refr->IsDeleted()) return;
				if (!refr->As<RE::Actor>()) {
					refr->Disable();
					refr->SetDelete(true);
					return;
				}
				// An actor deleted while its body still loads takes the game down in the movement
				// update: let it load, hide it, delete it a moment later.
				g_doomed.push_back({ refr->CreateRefHandle(), Clock::now(), {}, false });
				g_anyDoomed = true;
				DeleteDoomed();
			});
	}

	const char* GameApi::WeatherKind(const RE::TESWeather* a_weather)
	{
		using Kind = RE::TESWeather::WeatherDataFlag;
		if (!a_weather) return "";
		const auto& flags = a_weather->data.flags;
		return flags.any(Kind::kSnow)     ? "snow" :
		       flags.any(Kind::kRainy)    ? "rain" :
		       flags.any(Kind::kCloudy)   ? "cloudy" :
		       flags.any(Kind::kPleasant) ? "clear" :
		                                    "";
	}

	void GameApi::OnFrame()
	{
		if (!g_anyDoomed) return;
		static std::atomic<std::int64_t> next{ 0 };
		const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
		auto due = next.load();
		if (now < due || !next.compare_exchange_strong(due, now + 100)) return;
		GameThreadDispatcher::GetSingleton()->PostMutation("DeleteDoomed", DeleteDoomed);
	}

	bool GameApi::SetGameHour(float a_hour)
	{
		if (!std::isfinite(a_hour)) return false;
		float wrapped = std::fmod(a_hour, 24.0f);
		if (wrapped < 0.0f) wrapped += 24.0f;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetGameHour",
			[wrapped]() {
				if (auto* cal = RE::Calendar::GetSingleton(); cal && cal->gameHour) {
					cal->gameHour->value = wrapped;
				}
			});
	}

	bool GameApi::SetTimeScale(float a_scale)
	{
		if (!std::isfinite(a_scale) || a_scale < 0.0f) return false;
		const float clamped = std::clamp(a_scale, 0.0f, 10000.0f);
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetTimeScale",
			[clamped]() {
				if (auto* cal = RE::Calendar::GetSingleton(); cal && cal->timeScale) {
					cal->timeScale->value = clamped;
				}
			});
	}

	bool GameApi::ForceWeather(RE::FormID a_weatherId, bool a_override)
	{
		if (a_weatherId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"ForceWeather",
			[a_weatherId, a_override]() {
				auto* sky = RE::Sky::GetSingleton();
				auto* weather = RE::TESForm::LookupByID<RE::TESWeather>(a_weatherId);
				if (sky && weather) {
					sky->ForceWeather(weather, a_override);
				}
			});
	}

	bool GameApi::ReleaseWeatherOverride()
	{
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"ReleaseWeatherOverride",
			[]() {
				if (auto* sky = RE::Sky::GetSingleton(); sky) {
					sky->ReleaseWeatherOverride();
				}
			});
	}

	bool GameApi::SetActivationBlocked(RE::FormID a_refId, bool a_blocked)
	{
		if (a_refId == 0) return false;
		return GameThreadDispatcher::GetSingleton()->PostMutation(
			"SetActivationBlocked",
			[a_refId, a_blocked]() {
				if (auto* refr = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId); refr && !refr->IsDeleted()) {
					// Vanilla ObjectReference.BlockActivation adds kGameOnlyExtra so blocked state saves.
					refr->AddChange(RE::TESObjectREFR::ChangeFlags::kGameOnlyExtra);
					refr->SetActivationBlocked(a_blocked);
				}
			});
	}
}
