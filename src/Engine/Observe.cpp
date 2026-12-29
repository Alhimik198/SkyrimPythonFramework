#include "Engine/Observe.h"

#include "Engine/GameThreadDispatcher.h"
#include "Engine/ObjectHandle.h"
#include "Engine/PathLine.h"

#include <queue>

// The sound watcher and the path search are adapted from X-Ray (Copyright (C) 2026 Alhimik,
// GPL-3.0-or-later): see THIRD_PARTY_NOTICES.md.

namespace SPF::Engine::Observe
{
	namespace
	{
		template <typename T, typename F>
		std::optional<T> Ask(const char* a_tag, F&& a_fn)
		{
			auto res = GameThreadDispatcher::GetSingleton()->RunSyncQuery<std::optional<T>>(a_tag, std::forward<F>(a_fn));
			return res ? std::move(*res) : std::nullopt;
		}

		std::string Text(const char* a_text) { return a_text ? a_text : ""; }

		// ------------------------------------------------------------------
		// Sounds: the engine keeps no usable list of what plays, so starts and stops are noted.
		// ------------------------------------------------------------------
		constexpr std::uint64_t kWatchMs = 60000;  // recorded this long after the last question
		constexpr std::size_t   kMaxSounds = 256;
		constexpr std::uint32_t kMusic = 1u << 5;  // BSGameSound: sound type

		struct SoundData  // read out of a BSGameSound
		{
			RE::BSResource::ID          file{};
			std::uint32_t               type{ 0 };
			std::uint32_t               durationMs{ 0 };
			float                       volume{ 1.0f };
			const RE::BSISoundCategory* category{ nullptr };
		};
		struct Heard
		{
			const RE::BSGameSound* key{ nullptr };
			SoundData              data;
			RE::NiPoint3           pos;
			std::uint64_t          started{ 0 };
			std::uint64_t          stopped{ 0 };
		};
		struct Place
		{
			RE::NiPoint3  pos;
			std::uint64_t at{ 0 };
		};

		std::mutex                                       g_soundLock;
		std::deque<Heard>                                g_heard;
		std::unordered_map<const RE::BSGameSound*, Place> g_places;
		std::atomic<std::uint64_t>                       g_watchUntil{ 0 };

		bool Watching() noexcept { return ::GetTickCount64() < g_watchUntil.load(std::memory_order_relaxed); }

		SoundData Read(const RE::BSGameSound* a_sound) noexcept
		{
			static_assert(sizeof(RE::BSGameSound) == 0xC8);
			static_assert(sizeof(RE::BSResource::ID) == 0xC);
			SoundData   out;
			const auto* raw = reinterpret_cast<const std::byte*>(a_sound);
			std::memcpy(&out.file, raw + 0x40, sizeof(out.file));
			std::memcpy(&out.type, raw + 0x50, sizeof(out.type));
			std::memcpy(&out.durationMs, raw + 0x60, sizeof(out.durationMs));
			std::memcpy(&out.volume, raw + 0x70, sizeof(out.volume));
			std::memcpy(&out.category, raw + 0xB0, sizeof(out.category));
			return out;
		}

		struct SetPositionHook
		{
			static void thunk(RE::BSGameSound* a_this, const RE::NiPoint3& a_pos)
			{
				func(a_this, a_pos);
				if (!Watching()) return;
				std::scoped_lock lk(g_soundLock);
				if (g_places.size() > 1024) g_places.clear();
				g_places[a_this] = { a_pos, ::GetTickCount64() };
				for (auto it = g_heard.rbegin(); it != g_heard.rend(); ++it) {
					if (it->key == a_this) {
						if (!it->stopped) it->pos = a_pos;
						break;
					}
				}
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};
		struct PlayHook
		{
			static void thunk(RE::BSGameSound* a_this)
			{
				func(a_this);
				if (!Watching()) return;
				const auto data = Read(a_this);
				if (data.type & kMusic) return;
				const auto       now = ::GetTickCount64();
				std::scoped_lock lk(g_soundLock);
				const auto       place = g_places.find(a_this);
				if (place == g_places.end() || now - place->second.at > 5000) return;  // not a sound of the world
				if (g_heard.size() >= kMaxSounds) g_heard.pop_front();
				g_heard.push_back({ a_this, data, place->second.pos, now, 0 });
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};
		struct StopHook
		{
			static void thunk(RE::BSGameSound* a_this)
			{
				func(a_this);
				if (!Watching()) return;
				std::scoped_lock lk(g_soundLock);
				g_places.erase(a_this);
				for (auto it = g_heard.rbegin(); it != g_heard.rend(); ++it) {
					if (it->key == a_this) {
						if (!it->stopped) it->stopped = ::GetTickCount64();
						break;
					}
				}
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		std::uint64_t FileKey(const RE::BSResource::ID& a_id) { return (static_cast<std::uint64_t>(a_id.dir) << 32) | a_id.file; }

		std::string FormName(const RE::TESForm* a_form)
		{
			auto name = Text(a_form->GetFormEditorID());
			return name.empty() ? Text(a_form->GetName()) : name;
		}

		// Game thread. File -> the descriptor that plays it.
		const RE::BGSSoundDescriptorForm* FindDescriptor(const RE::BSResource::ID& a_file)
		{
			static const auto index = [] {
				std::unordered_map<std::uint64_t, const RE::BGSSoundDescriptorForm*> out;
				if (auto* data = RE::TESDataHandler::GetSingleton(); data) {
					for (const auto* form : data->GetFormArray<RE::BGSSoundDescriptorForm>()) {
						const auto* sound = form && form->soundDescriptor ? skyrim_cast<RE::BGSStandardSoundDef*>(form->soundDescriptor) : nullptr;
						if (!sound) continue;
						for (const auto& file : sound->soundFiles) out.emplace(FileKey(file), form);
					}
				}
				return out;
			}();
			const auto it = index.find(FileKey(a_file));
			return it != index.end() ? it->second : nullptr;
		}

		// Game thread.
		bool Loops(const RE::BGSSoundDescriptorForm* a_form)
		{
			using Looping = RE::BGSStandardSoundDef::LengthCharacteristics::Looping;
			const auto* sound = a_form && a_form->soundDescriptor ? skyrim_cast<RE::BGSStandardSoundDef*>(a_form->soundDescriptor) : nullptr;
			return sound && sound->lengthCharacteristics.looping.any(Looping::kLoop, Looping::kEnvelopeFast, Looping::kEnvelopeSlow);
		}

		// ------------------------------------------------------------------
		// Navmesh (game thread)
		// ------------------------------------------------------------------
		using Meshes = std::vector<const RE::BSNavmesh*>;
		using TF = RE::BSNavmeshTriangle::TriangleFlag;

		Meshes LoadedMeshes(std::unordered_map<std::uint32_t, std::uint32_t>* a_byId = nullptr)
		{
			Meshes     out;
			const auto add = [&](RE::TESObjectCELL* a_cell) {
				const auto* list = a_cell && a_cell->IsAttached() ? a_cell->GetRuntimeData().navMeshes : nullptr;
				if (!list) return;
				for (const auto& item : list->navMeshes) {
					auto* mesh = static_cast<RE::BSNavmesh*>(item.get());
					if (!mesh || mesh->triangles.empty() || mesh->triangles.size() > 0xFFFF) continue;
					if (a_byId) a_byId->emplace(mesh->QNavmeshID(), static_cast<std::uint32_t>(out.size()));
					out.push_back(mesh);
				}
			};
			const auto* player = RE::PlayerCharacter::GetSingleton();
			auto*       cell = player ? player->GetParentCell() : nullptr;
			auto*       tes = RE::TES::GetSingleton();
			if (cell && cell->IsInteriorCell()) {
				add(cell);
			} else if (tes && tes->gridCells) {
				for (std::uint32_t x = 0; x < tes->gridCells->length; ++x) {
					for (std::uint32_t y = 0; y < tes->gridCells->length; ++y) add(tes->gridCells->GetCell(x, y));
				}
			}
			return out;
		}

		struct Corners
		{
			RE::NiPoint3 a, b, c;
			RE::NiPoint3 Center() const { return (a + b + c) / 3.0f; }
		};

		bool Triangle(const RE::BSNavmesh& a_mesh, std::size_t a_index, Corners& a_out)
		{
			if (a_index >= a_mesh.triangles.size()) return false;
			const auto& tri = a_mesh.triangles[static_cast<std::uint32_t>(a_index)];
			const auto  count = a_mesh.vertices.size();
			if (tri.triangleFlags.any(TF::kDeleted) || tri.vertices[0] >= count || tri.vertices[1] >= count || tri.vertices[2] >= count) return false;
			a_out = { a_mesh.vertices[tri.vertices[0]].location, a_mesh.vertices[tri.vertices[1]].location, a_mesh.vertices[tri.vertices[2]].location };
			return true;
		}

		// How far a point is from a triangle: straight up or down when inside it, else to its middle.
		float Away(const Corners& a_t, const RE::NiPoint3& a_p)
		{
			const auto side = [&](const RE::NiPoint3& a_1, const RE::NiPoint3& a_2) {
				return (a_2.x - a_1.x) * (a_p.y - a_1.y) - (a_2.y - a_1.y) * (a_p.x - a_1.x);
			};
			const float ab = side(a_t.a, a_t.b), bc = side(a_t.b, a_t.c), ca = side(a_t.c, a_t.a);
			const auto  center = a_t.Center();
			const bool  inside = (ab >= 0 && bc >= 0 && ca >= 0) || (ab <= 0 && bc <= 0 && ca <= 0);
			if (inside) {
				const float area = ab + bc + ca;
				const float z = std::abs(area) > 1.0f ? (bc * a_t.a.z + ca * a_t.b.z + ab * a_t.c.z) / area : center.z;
				return std::abs(z - a_p.z);
			}
			return std::hypot(center.x - a_p.x, center.y - a_p.y, 2.0f * (center.z - a_p.z));
		}
	}

	void Install()
	{
		if (REL::Module::IsVR()) return;
		REL::Relocation<std::uintptr_t> table{ RE::VTABLE_BSXAudio2GameSound[0] };
		// Sounds already play now: the originals go into place before the slots are live.
		const auto* slots = reinterpret_cast<const std::uintptr_t*>(table.address());
		SetPositionHook::func = slots[0x0F];
		PlayHook::func = slots[0x15];
		StopHook::func = slots[0x17];
		table.write_vfunc(0x0F, SetPositionHook::thunk);
		table.write_vfunc(0x15, PlayHook::thunk);
		table.write_vfunc(0x17, StopHook::thunk);
		logger::info("[Observe] Hooked game sounds.");
	}

	std::optional<std::vector<Clip>> GetActiveClips(RE::FormID a_actorId)
	{
		return Ask<std::vector<Clip>>("GetActiveClips", [a_actorId]() -> std::optional<std::vector<Clip>> {
			auto*                          actor = ObjectHandle::ResolveActorByIdOnGameThread(a_actorId);
			RE::BSAnimationGraphManagerPtr manager;
			if (!actor || !actor->Is3DLoaded() || !actor->GetAnimationGraphManager(manager) || !manager) return std::nullopt;
			std::vector<Clip>     out;
			auto&                 runtime = manager->GetRuntimeData();
			RE::BSSpinLockGuard   lk(runtime.updateLock);  // animation jobs change the list
			if (runtime.activeGraph >= manager->graphs.size()) return out;
			const auto& graph = manager->graphs[runtime.activeGraph];
			const auto* behavior = graph ? graph->behaviorGraph : nullptr;
			if (!behavior || !behavior->activeNodes) return out;
			const auto clipTable = REL::Relocation<std::uintptr_t>{ RE::VTABLE_hkbClipGenerator[0] }.address();
			for (const auto& info : *behavior->activeNodes) {
				const auto* node = info.nodeClone;
				if (!node || *reinterpret_cast<const std::uintptr_t*>(node) != clipTable) continue;
				const auto* clip = reinterpret_cast<const RE::hkbClipGenerator*>(node);
				Clip        item;
				item.node = Text(clip->name.data());
				item.animation = Text(clip->animationName.data());
				item.time = clip->localTime;
				item.speed = clip->playbackSpeed;
				item.looping = clip->mode.any(RE::hkbClipGenerator::PlaybackMode::kModeLooping);
				item.finished = clip->atEnd;
				if (clip->binding && clip->binding->animation) item.duration = clip->binding->animation->duration;
				out.push_back(std::move(item));
			}
			return out;
		});
	}

	std::optional<std::map<std::string, RE::NiPoint3>> GetNodePositions(RE::FormID a_refId, std::vector<std::string> a_names)
	{
		using Result = std::map<std::string, RE::NiPoint3>;
		return Ask<Result>("GetNodePositions", [a_refId, names = std::move(a_names)]() -> std::optional<Result> {
			auto* ref = ObjectHandle::ResolveRefrByIdOnGameThread(a_refId);
			auto* root = ref && !ref->IsDeleted() ? ref->Get3D() : nullptr;
			if (!root) return std::nullopt;
			Result out;
			for (const auto& name : names) {
				if (const auto* node = root->GetObjectByName(RE::BSFixedString(name)); node) out[name] = node->world.translate;
			}
			return out;
		});
	}

	std::optional<std::vector<Sound>> GetRecentSounds(float a_seconds, float a_radius)
	{
		g_watchUntil.store(::GetTickCount64() + kWatchMs, std::memory_order_relaxed);
		return Ask<std::vector<Sound>>("GetRecentSounds", [a_seconds, a_radius]() -> std::optional<std::vector<Sound>> {
			const auto* player = RE::PlayerCharacter::GetSingleton();
			if (!player) return std::nullopt;
			std::vector<Heard> heard;
			{
				std::scoped_lock lk(g_soundLock);
				heard.assign(g_heard.begin(), g_heard.end());
			}
			const auto         now = ::GetTickCount64();
			std::vector<Sound> out;
			for (const auto& item : heard) {
				Sound sound;
				sound.age = static_cast<float>(now - item.started) / 1000.0f;
				sound.duration = static_cast<float>(item.data.durationMs) / 1000.0f;
				// A sound that ends by itself is not always stopped through the hooked function.
				const auto* form = FindDescriptor(item.data.file);
				sound.playing = !item.stopped && (item.data.durationMs == 0 || sound.age < sound.duration || Loops(form));
				sound.pos = item.pos;
				sound.distance = item.pos.GetDistance(player->GetPosition());
				if ((!sound.playing && sound.age > a_seconds) || (a_radius > 0.0f && sound.distance > a_radius)) continue;
				sound.volume = item.data.volume;
				sound.file = item.data.file.file;
				sound.dir = item.data.file.dir;
				if (form) {
					sound.descriptorId = form->GetFormID();
					sound.name = FormName(form);
				}
				// Categories are forms and live as long as the game data.
				if (const auto* category = item.data.category ? skyrim_cast<const RE::BGSSoundCategory*>(item.data.category) : nullptr; category) {
					sound.category = FormName(category);
				}
				out.push_back(std::move(sound));
			}
			return out;
		});
	}

	std::optional<Path> FindPath(RE::NiPoint3 a_from, RE::NiPoint3 a_to)
	{
		return Ask<Path>("FindPath", [a_from, a_to]() -> std::optional<Path> {
			constexpr float       kFar = 340.0f;  // this far from any navmesh is off it
			constexpr std::size_t kMaxVisits = 20000;
			constexpr float       kBody = 28.0f;  // keep this far from the ends of an edge

			Path                                             out;
			std::unordered_map<std::uint32_t, std::uint32_t> byId;
			const auto                                       meshes = LoadedMeshes(&byId);
			const auto key = [](std::uint32_t a_mesh, std::uint32_t a_tri) { return (static_cast<std::uint64_t>(a_mesh) << 16) | a_tri; };
			constexpr auto none = std::numeric_limits<std::uint64_t>::max();
			auto           start = none, goal = none;
			float          startAway = kFar, goalAway = kFar;
			Corners        corners;
			for (std::uint32_t m = 0; m < meshes.size(); ++m) {
				for (std::uint32_t t = 0; t < meshes[m]->triangles.size(); ++t) {
					if (!Triangle(*meshes[m], t, corners)) continue;
					if (const float away = Away(corners, a_from); away < startAway) startAway = away, start = key(m, t);
					if (const float away = Away(corners, a_to); away < goalAway) goalAway = away, goal = key(m, t);
				}
			}
			// Too far to be loaded: the way leads as near to it as the loaded area allows.
			const bool unloaded = goal == none && std::hypot(a_to.x - a_from.x, a_to.y - a_from.y) > 4096.0f;
			if (start == none || goal == none && !unloaded) {
				out.note = start == none ? "start is off the navmesh" : "goal is off the navmesh";
				return out;
			}

			struct Node
			{
				RE::NiPoint3  pos;  // where the way comes into the triangle
				float         cost{ 0.0f };
				std::uint64_t from{ 0 };
				bool          closed{ false };
				RE::NiPoint3  edge[2]{};  // the edge it comes through
			};
			using Item = std::pair<float, std::uint64_t>;
			std::unordered_map<std::uint64_t, Node>                           nodes;
			std::priority_queue<Item, std::vector<Item>, std::greater<Item>> open;
			nodes[start] = { a_from, 0.0f, start };
			open.push({ a_from.GetDistance(a_to), start });
			auto        nearest = start;
			float       nearestAway = a_from.GetDistance(a_to);
			std::size_t visits = 0;
			while (!open.empty() && visits < kMaxVisits) {
				const auto current = open.top().second;
				open.pop();
				auto& node = nodes[current];
				if (std::exchange(node.closed, true)) continue;
				++visits;
				if (current == goal) {
					out.reachable = true;
					nearest = goal;
					break;
				}
				const auto pos = node.pos;
				const auto cost = node.cost;
				if (const float away = pos.GetDistance(a_to); away < nearestAway) nearestAway = away, nearest = current;

				const auto  m = static_cast<std::uint32_t>(current >> 16);
				const auto& mesh = *meshes[m];
				const auto& tri = mesh.triangles[static_cast<std::uint32_t>(current & 0xFFFF)];
				for (int edge = 0; edge < 3; ++edge) {
					auto nextMesh = m;
					auto nextTri = tri.triangles[edge];
					if (nextTri == 0xFFFF) continue;
					if (tri.triangleFlags.any(static_cast<TF>(1 << edge))) {  // then it is an index of a link
						if (nextTri >= mesh.extraEdgeInfo.size()) continue;
						const auto& link = mesh.extraEdgeInfo[nextTri];
						const auto  other = byId.find(link.portal.otherMeshID);
						if (other == byId.end() || link.type.any(RE::EDGE_EXTRA_INFO_TYPE::kLedgeUp) && !link.type.any(RE::EDGE_EXTRA_INFO_TYPE::kLedgeDown)) continue;
						nextMesh = other->second;
						nextTri = link.portal.triangle;
					}
					if (!Triangle(*meshes[nextMesh], nextTri, corners)) continue;
					const auto  next = key(nextMesh, nextTri);
					// Triangles outdoors are huge: their middles would lead far aside. The way goes through
					// the place on the edge that is best for getting from here to the goal.
					const RE::NiPoint3 one = mesh.vertices[tri.vertices[edge]].location, two = mesh.vertices[tri.vertices[(edge + 1) % 3]].location;
					RE::NiPoint3       gate = one;
					float              shortest = std::numeric_limits<float>::max();
					for (const float part : { 0.1f, 0.3f, 0.5f, 0.7f, 0.9f }) {
						const auto  at = PathLine::Between(one, two, part);
						const float length = pos.GetDistance(at) + at.GetDistance(a_to);
						if (length < shortest) shortest = length, gate = at;
					}
					const float total = cost + pos.GetDistance(gate);
					const auto  known = nodes.find(next);
					if (known != nodes.end() && known->second.cost <= total) continue;
					nodes[next] = { gate, total, current, false, { one, two } };
					open.push({ total + gate.GetDistance(a_to), next });
				}
			}
			std::vector<PathLine::Gate<RE::NiPoint3>> gates;
			for (auto at = nearest; at != start; at = nodes[at].from) {
				const auto& node = nodes[at];
				gates.push_back(PathLine::MakeGate(node.edge[0], node.edge[1], nodes[node.from].pos, kBody));
			}
			std::ranges::reverse(gates);
			if (out.reachable) out.points = PathLine::Pull(a_from, gates, a_to);
			else if (nearest == start) out.points = { a_from };
			else out.points = PathLine::Pull(a_from, gates, nodes[nearest].pos);
			if (!out.reachable) out.note = unloaded ? "goal is not loaded" : visits >= kMaxVisits ? "too far" : "no way";
			return out;
		});
	}

	std::optional<std::vector<float>> GetNavmesh(RE::NiPoint3 a_center, float a_radius)
	{
		return Ask<std::vector<float>>("GetNavmesh", [a_center, a_radius]() -> std::optional<std::vector<float>> {
			std::vector<float> out;
			Corners            t;
			for (const auto* mesh : LoadedMeshes()) {
				for (std::uint32_t i = 0; i < mesh->triangles.size() && out.size() < 9 * 6000; ++i) {
					if (!Triangle(*mesh, i, t)) continue;
					const auto center = t.Center();
					if (std::hypot(center.x - a_center.x, center.y - a_center.y) > a_radius) continue;
					for (const auto& p : { t.a, t.b, t.c }) out.insert(out.end(), { p.x, p.y, p.z });
				}
			}
			return out;
		});
	}

	std::optional<nlohmann::json> GetNavmeshFacts(RE::NiPoint3 a_center, float a_radius)
	{
		return Ask<nlohmann::json>("GetNavmeshFacts", [a_center, a_radius]() -> std::optional<nlohmann::json> {
			using Json = nlohmann::json;
			constexpr std::uint16_t kWater = 0x200;
			constexpr std::size_t   kMost = 400;
			const auto              at = [](const RE::NiPoint3& a_p) { return Json{ { "x", a_p.x }, { "y", a_p.y }, { "z", a_p.z } }; };
			const auto              close = [&](const RE::NiPoint3& a_p) { return std::hypot(a_p.x - a_center.x, a_p.y - a_center.y) <= a_radius; };
			std::size_t             triangles = 0, water = 0, preferred = 0, narrow = 0, meshCount = 0, unlinked = 0;
			Json                    doors = Json::array(), covers = Json::array(), waters = Json::array(), ledges = Json::array(), ids = Json::array();
			Corners                 t;
			std::unordered_map<std::uint32_t, std::uint32_t> byId;
			for (const auto* mesh : LoadedMeshes(&byId)) {
				std::size_t mine = 0;
				for (std::uint32_t i = 0; i < mesh->triangles.size(); ++i) {
					if (!Triangle(*mesh, i, t) || !close(t.Center())) continue;
					++mine;
					const auto& tri = mesh->triangles[i];
					const auto  flags = static_cast<std::uint16_t>(tri.triangleFlags.underlying());
					preferred += tri.triangleFlags.any(TF::kPreferred);
					narrow += tri.triangleFlags.any(TF::kNoLargeCreatures);
					if (flags & kWater) {
						++water;
						if (waters.size() < kMost) waters.push_back(at(t.Center()));
					}
					// Four bits of height for the edges 0-1 and 1-2. `coverArray` is not what the library
					// says: its two numbers are not the ends of one edge.
					const auto traversal = static_cast<std::uint16_t>(tri.traversalFlags.underlying());
					for (int edge = 0; edge < 2; ++edge) {
						if (!((traversal >> (edge * 6)) & 0xF) || covers.size() >= kMost) continue;
						covers.push_back({ at(mesh->vertices[tri.vertices[edge]].location), at(mesh->vertices[tri.vertices[edge + 1]].location) });
					}
					for (int edge = 0; edge < 3; ++edge) {
						if (!tri.triangleFlags.any(static_cast<TF>(1 << edge)) || tri.triangles[edge] >= mesh->extraEdgeInfo.size()) continue;
						const auto& link = mesh->extraEdgeInfo[tri.triangles[edge]];
						if (link.type.any(RE::EDGE_EXTRA_INFO_TYPE::kLedgeUp, RE::EDGE_EXTRA_INFO_TYPE::kLedgeDown) && ledges.size() < kMost) ledges.push_back(at(t.Center()));
						unlinked += !byId.contains(link.portal.otherMeshID);
					}
				}
				if (!mine) continue;
				++meshCount;
				triangles += mine;
				ids.push_back(const_cast<RE::BSNavmesh*>(mesh)->QNavmeshID());
				for (const auto& door : mesh->doorPortals) {
					if (Triangle(*mesh, door.owningTriangleIndex, t) && close(t.Center())) doors.push_back(at(t.Center()));
				}
			}
			return Json{ { "meshes", meshCount }, { "mesh_ids", ids }, { "triangles", triangles }, { "water_triangles", water }, { "preferred_triangles", preferred },
				{ "small_only_triangles", narrow }, { "unlinked_edges", unlinked }, { "doors", doors }, { "covers", covers }, { "waters", waters }, { "ledges", ledges } };
		});
	}
}
