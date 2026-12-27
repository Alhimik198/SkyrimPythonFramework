#include "Engine/Shapes.h"

#include "Engine/GameThreadDispatcher.h"
#include "Engine/ObjectHandle.h"

#include <RE/H/hkQsTransform.h>
#include <RE/H/hkpBoxShape.h>
#include <RE/H/hkpCapsuleShape.h>
#include <RE/H/hkpCompressedMeshShape.h>
#include <RE/H/hkpConvexVerticesShape.h>
#include <RE/H/hkpListShape.h>
#include <RE/H/hkpMoppBvTreeShape.h>
#include <RE/H/hkpRigidBody.h>
#include <RE/H/hkpSphereShape.h>

#include <numbers>

namespace SPF::Engine::Shapes
{
	namespace
	{
		using namespace Overlap;

		constexpr std::size_t kMostPieces = 6000;  // of one thing near the place in question
		constexpr std::size_t kMostThings = 600;

		struct Thing
		{
			RE::FormID         ref{ 0 }, base{ 0 };
			RE::NiPoint3       origin;
			bool               building{ false };
			std::vector<Piece> pieces;
			Box                box;   // of the pieces that were kept
			Box                full;  // of the whole thing
			int                unread{ 0 };
		};

		Vec ToVec(const RE::hkVector4& a_v)
		{
			alignas(16) float v[4];
			_mm_store_ps(v, a_v.quad);
			return { v[0], v[1], v[2] };
		}
		Vec ToVec(const RE::NiPoint3& a_p) { return { a_p.x, a_p.y, a_p.z }; }

		struct Place  // where a shape stands: turned, then moved, both in units of Havok
		{
			std::array<Vec, 3> axes{ Vec{ 1, 0, 0 }, Vec{ 0, 1, 0 }, Vec{ 0, 0, 1 } };
			Vec                move;

			Vec Turned(const Vec& p) const
			{
				return { axes[0].x * p.x + axes[1].x * p.y + axes[2].x * p.z,
					axes[0].y * p.x + axes[1].y * p.y + axes[2].y * p.z,
					axes[0].z * p.x + axes[1].z * p.y + axes[2].z * p.z };
			}
			Vec At(const Vec& p) const
			{
				const auto t = Turned(p);
				return { t.x + move.x, t.y + move.y, t.z + move.z };
			}
			Place Within(const Place& a_inner) const
			{
				return { { Turned(a_inner.axes[0]), Turned(a_inner.axes[1]), Turned(a_inner.axes[2]) }, At(a_inner.move) };
			}
			bool Sound() const  // a rotation and nothing else; anything else was read wrongly
			{
				const auto dot = [](const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
				for (int i = 0; i < 3; ++i) {
					if (!(std::abs(dot(axes[i], axes[i]) - 1.0) < 0.05) || !(std::abs(dot(axes[i], axes[(i + 1) % 3])) < 0.05)) return false;
				}
				return std::isfinite(move.x + move.y + move.z) && std::abs(move.x) + std::abs(move.y) + std::abs(move.z) < 1e5;
			}
		};
		Place ToPlace(const RE::hkTransform& a_t)
		{
			return { { ToVec(a_t.rotation.col0), ToVec(a_t.rotation.col1), ToVec(a_t.rotation.col2) }, ToVec(a_t.translation) };
		}

		class Reader
		{
		public:
			Reader(Thing& a_out, const Box& a_near, double a_unit) :
				out(a_out), nearby(a_near), unit(a_unit) {}

			void Read(const RE::hkpShape* a_shape, const Place& a_place, int a_depth = 0)
			{
				if (!a_shape || a_depth > 8) return;
				using enum RE::hkpShapeType;
				const auto* raw = reinterpret_cast<const std::byte*>(a_shape);
				switch (a_shape->type) {
				case kSphere:
					Keep(MakeCapsule(World(a_place, {}), World(a_place, {}), static_cast<const RE::hkpSphereShape*>(a_shape)->radius * unit));
					break;
				case kCapsule: {
					const auto* capsule = static_cast<const RE::hkpCapsuleShape*>(a_shape);
					Keep(MakeCapsule(World(a_place, ToVec(capsule->vertexA)), World(a_place, ToVec(capsule->vertexB)), capsule->radius * unit));
					break;
				}
				case kBox: {
					// Here and in the hulls Havok keeps the corners drawn in by the radius, up to 7 units.
					const auto* box = static_cast<const RE::hkpBoxShape*>(a_shape);
					const auto  half = ToVec(box->halfExtents);
					Keep(MakeBox(World(a_place, {}), a_place.axes, { std::abs(half.x) * unit, std::abs(half.y) * unit, std::abs(half.z) * unit }, Rounding(box)));
					break;
				}
				case kConvexVertices:
					Hull(static_cast<const RE::hkpConvexVerticesShape*>(a_shape), a_place);
					break;
				case kCylinder: {  // the class is not in CommonLib: radius 28, ends 30 and 40
					Cylinder(ToVec(*reinterpret_cast<const RE::hkVector4*>(raw + 0x30)), ToVec(*reinterpret_cast<const RE::hkVector4*>(raw + 0x40)),
						*reinterpret_cast<const float*>(raw + 0x28), Rounding(static_cast<const RE::hkpConvexShape*>(a_shape)), a_place);
					break;
				}
				case kList: {
					const auto& children = static_cast<const RE::hkpListShape*>(a_shape)->childInfo;
					for (std::int32_t i = 0; i < std::min(children.size(), 512); ++i) Read(children[i].shape, a_place, a_depth + 1);
					break;
				}
				case kMOPP:
					Read(static_cast<const RE::hkpMoppBvTreeShape*>(a_shape)->child.childShape, a_place, a_depth + 1);
					break;
				case kConvexTranslate: {  // child 28, its place 40
					Place inner;
					inner.move = ToVec(*reinterpret_cast<const RE::hkVector4*>(raw + 0x40));
					Child(*reinterpret_cast<const RE::hkpShape* const*>(raw + 0x30), a_place, inner, a_depth);
					break;
				}
				case kConvexTransform:
					Child(*reinterpret_cast<const RE::hkpShape* const*>(raw + 0x30), a_place, ToPlace(*reinterpret_cast<const RE::hkTransform*>(raw + 0x40)), a_depth);
					break;
				case kTransform:  // child 20, its place 50
					Child(*reinterpret_cast<const RE::hkpShape* const*>(raw + 0x28), a_place, ToPlace(*reinterpret_cast<const RE::hkTransform*>(raw + 0x50)), a_depth);
					break;
				case kCompressedMesh:
					Mesh(static_cast<const RE::hkpCompressedMeshShape*>(a_shape), a_place);
					break;
				default:
					++out.unread;
				}
			}

		private:
			Vec World(const Place& a_place, const Vec& a_point) const
			{
				const auto p = a_place.At(a_point);
				return { p.x * unit, p.y * unit, p.z * unit };
			}

			double Rounding(const RE::hkpConvexShape* a_shape) const
			{
				return a_shape->radius > 0.0f && a_shape->radius < 1.0f ? a_shape->radius * unit : 0.0;
			}

			void Child(const RE::hkpShape* a_child, const Place& a_place, const Place& a_inner, int a_depth)
			{
				if (a_child && a_inner.Sound()) {
					Read(a_child, a_place.Within(a_inner), a_depth + 1);
				} else {
					++out.unread;
				}
			}

			void Keep(Piece a_piece)
			{
				out.full.Add(a_piece.box.low);
				out.full.Add(a_piece.box.high);
				if (!a_piece.box.Meets(nearby)) return;
				if (out.pieces.size() >= kMostPieces) {
					if (out.pieces.size() == kMostPieces && !std::exchange(tooMany, true)) ++out.unread;
					return;
				}
				out.box.Add(a_piece.box.low);
				out.box.Add(a_piece.box.high);
				out.pieces.push_back(std::move(a_piece));
			}

			void Triangle(const Vec& a_a, const Vec& a_b, const Vec& a_c)
			{
				Box box;
				for (const auto* p : { &a_a, &a_b, &a_c }) box.Add(*p);
				if (box.Meets(nearby)) {
					Keep(MakeTriangle(a_a, a_b, a_c));
				} else {
					out.full.Add(box.low);
					out.full.Add(box.high);
				}
			}

			void Hull(const RE::hkpConvexVerticesShape* a_hull, const Place& a_place)
			{
				std::vector<Vec> points, normals;
				const auto       count = std::min(a_hull->numVertices, a_hull->rotatedVertices.size() * 4);
				for (std::int32_t i = 0; i < count; ++i) {
					const auto&       four = a_hull->rotatedVertices[i / 4];
					alignas(16) float x[4], y[4], z[4];
					_mm_store_ps(x, four.x.quad);
					_mm_store_ps(y, four.y.quad);
					_mm_store_ps(z, four.z.quad);
					points.push_back(World(a_place, { x[i % 4], y[i % 4], z[i % 4] }));
				}
				for (std::int32_t i = 0; i < a_hull->planeEquations.size(); ++i) normals.push_back(a_place.Turned(ToVec(a_hull->planeEquations[i])));
				if (points.empty()) {
					++out.unread;
				} else {
					Keep(MakeHull(std::move(points), std::move(normals), Rounding(a_hull)));
				}
			}

			void Cylinder(const Vec& a_from, const Vec& a_to, float a_radius, double a_rounding, const Place& a_place)
			{
				RE::NiPoint3 axis(static_cast<float>(a_to.x - a_from.x), static_cast<float>(a_to.y - a_from.y), static_cast<float>(a_to.z - a_from.z));
				if (!(axis.Length() > 1e-4f) || !(a_radius > 0.0f && a_radius < 100.0f)) {
					++out.unread;
					return;
				}
				axis.Unitize();
				auto side = axis.Cross(std::abs(axis.z) < 0.8f ? RE::NiPoint3(0, 0, 1) : RE::NiPoint3(1, 0, 0));
				side.Unitize();
				const auto       other = axis.Cross(side);
				std::vector<Vec> points;
				for (int i = 0; i < 12; ++i) {
					const float angle = std::numbers::pi_v<float> * static_cast<float>(i) / 6.0f;
					const auto  rim = (side * std::cos(angle) + other * std::sin(angle)) * a_radius;
					for (const auto* end : { &a_from, &a_to }) points.push_back(World(a_place, { end->x + rim.x, end->y + rim.y, end->z + rim.z }));
				}
				Keep(MakeHull(std::move(points), { a_place.Turned(ToVec(axis)) }, a_rounding));
			}

			// The way to read this packed mesh comes from X-Ray, a mod of the same author.
			void Mesh(const RE::hkpCompressedMeshShape* a_mesh, const Place& a_place)
			{
				const auto place = [&](const Vec& p, std::uint16_t a_index) {
					if (a_index >= a_mesh->transforms.size()) return World(a_place, p);
					const auto&       t = a_mesh->transforms[a_index];
					alignas(16) float q[4];
					_mm_store_ps(q, t.rotation.vec.quad);
					const auto   scale = ToVec(t.scale), move = ToVec(t.translation);
					const Vec    v{ p.x * scale.x, p.y * scale.y, p.z * scale.z };
					const Vec    d{ 2 * (q[1] * v.z - q[2] * v.y), 2 * (q[2] * v.x - q[0] * v.z), 2 * (q[0] * v.y - q[1] * v.x) };
					return World(a_place, { v.x + q[3] * d.x + q[1] * d.z - q[2] * d.y + move.x,
											  v.y + q[3] * d.y + q[2] * d.x - q[0] * d.z + move.y,
											  v.z + q[3] * d.z + q[0] * d.y - q[1] * d.x + move.z });
				};
				const auto& bigs = a_mesh->bigVertices;
				for (std::int32_t i = 0; i < a_mesh->bigTriangles.size(); ++i) {
					const auto& t = a_mesh->bigTriangles[i];
					if (t.a >= bigs.size() || t.b >= bigs.size() || t.c >= bigs.size()) continue;
					Triangle(place(ToVec(bigs[t.a]), t.transformIndex), place(ToVec(bigs[t.b]), t.transformIndex), place(ToVec(bigs[t.c]), t.transformIndex));
				}
				const double grain = a_mesh->error;
				if (!(grain > 0.0)) return;
				for (std::int32_t c = 0; c < a_mesh->chunks.size(); ++c) {
					const auto& chunk = a_mesh->chunks[c];
					const auto* from = &chunk;
					if (chunk.vertices.empty() && chunk.reference != 0xFFFF && chunk.reference < a_mesh->chunks.size()) from = &a_mesh->chunks[chunk.reference];
					const auto       origin = ToVec(from->offset);
					std::vector<Vec> points;
					for (std::int32_t i = 0; i + 2 < from->vertices.size(); i += 3) {
						points.push_back(place({ origin.x + from->vertices[i] * grain, origin.y + from->vertices[i + 1] * grain, origin.z + from->vertices[i + 2] * grain }, chunk.transformIndex));
					}
					const auto add = [&](std::int32_t a, std::int32_t b, std::int32_t d) {
						const std::size_t i = from->indices[a], j = from->indices[b], k = from->indices[d];
						if (i != j && j != k && i != k && std::max({ i, j, k }) < points.size()) Triangle(points[i], points[j], points[k]);
					};
					std::int32_t at = 0;
					for (std::int32_t s = 0; s < from->stripLengths.size(); ++s) {
						const std::int32_t length = from->stripLengths[s];
						if (at + length > from->indices.size()) break;
						for (std::int32_t k = 2; k < length; ++k) add(at + k - 2, at + k - 1, at + k);
						at += length;
					}
					for (; at + 2 < from->indices.size(); at += 3) add(at, at + 1, at + 2);
				}
			}

			Thing&     out;
			const Box& nearby;
			double     unit;
			bool       tooMany{ false };
		};

		bool Solid(RE::COL_LAYER a_layer)
		{
			using enum RE::COL_LAYER;
			switch (a_layer) {
			case kStatic:
			case kAnimStatic:
			case kTransparent:
			case kTransparentSmall:
			case kTransparentSmallAnim:
			case kClutter:
			case kWeapon:
			case kTrees:
			case kProps:
			case kTrap:
			case kBiped:
			case kBipedNoCC:
			case kDeadBip:
			case kDebrisSmall:
			case kDebrisLarge:
			case kGround:
			case kTerrain:
				return true;
			default:
				return false;
			}
		}

		void ReadBody(RE::bhkNiCollisionObject* a_object, Thing& a_out, const Box& a_near)
		{
			auto* world = a_object ? a_object->body.get() : nullptr;
			auto* body = world ? netimmerse_cast<RE::bhkRigidBody*>(world) : nullptr;
			auto* havok = body ? static_cast<RE::hkpRigidBody*>(body->referencedObject.get()) : nullptr;
			if (!havok || !havok->collidable.GetShape() || !Solid(havok->collidable.GetCollisionLayer())) return;
			// Not body->GetTransform(): for a bhkRigidBodyT that is the place of the model, not of the shape.
			const auto place = ToPlace(havok->motion.motionState.transform);
			if (!place.Sound()) {
				++a_out.unread;
				return;
			}
			Reader(a_out, a_near, 1.0 / std::max(RE::bhkWorld::GetWorldScale(), 1e-4f)).Read(havok->collidable.GetShape(), place);
		}

		std::optional<Thing> ReadThing(RE::TESObjectREFR* a_ref, const Box& a_near)
		{
			if (!a_ref || a_ref->IsDeleted() || a_ref->IsDisabled() || a_ref->IsPlayerRef()) return std::nullopt;
			auto*       root = a_ref->Get3D(false);
			const auto* base = a_ref->GetBaseObject();
			if (!root || !base) return std::nullopt;
			const auto& bound = root->worldBound;
			if (!(bound.radius > 0.0f)) return std::nullopt;
			Box around;
			around.Add(ToVec(bound.center), bound.radius * 1.2 + 16.0);  // the shape may be larger than the picture
			if (!around.Meets(a_near)) return std::nullopt;
			Thing out;
			out.ref = a_ref->GetFormID();
			out.base = base->GetFormID();
			out.origin = a_ref->GetPosition();
			out.building = base->Is(RE::FormType::Static, RE::FormType::Tree, RE::FormType::Door);
			RE::BSVisit::TraverseScenegraphCollision(root, [&](RE::bhkNiCollisionObject* a_object) {
				ReadBody(a_object, out, a_near);
				return RE::BSVisit::BSVisitControl::kContinue;
			});
			if (out.pieces.empty() && out.unread == 0) return std::nullopt;
			return out;
		}

		/// Everything but people that has a shape in the box.
		std::vector<Thing> ReadAround(const Box& a_near, RE::FormID a_but, int& a_unread)
		{
			std::vector<Thing> out;
			auto*              tes = RE::TES::GetSingleton();
			if (!tes) return out;
			std::vector<RE::NiPointer<RE::TESObjectREFR>> refs;  // the cell is locked while it lists them
			tes->ForEachReference([&](RE::TESObjectREFR* a_ref) {
				if (a_ref && a_ref->GetFormID() != a_but && !a_ref->Is(RE::FormType::ActorCharacter) && a_ref->Is3DLoaded()) refs.emplace_back(a_ref);
				return RE::BSContainer::ForEachResult::kContinue;
			});
			for (const auto& ref : refs) {
				if (auto thing = ReadThing(ref.get(), a_near)) {
					a_unread += thing->unread;
					if (thing->pieces.empty()) continue;
					if (out.size() >= kMostThings) {
						++a_unread;
						break;
					}
					out.push_back(std::move(*thing));
				}
			}
			return out;
		}

		RE::bhkWorld* World()
		{
			const auto* player = RE::PlayerCharacter::GetSingleton();
			const auto* cell = player && player->Is3DLoaded() ? player->GetParentCell() : nullptr;
			return cell ? cell->GetbhkWorld() : nullptr;
		}

		double Thinnest(const Box& a_box)
		{
			return std::min({ a_box.high.x - a_box.low.x, a_box.high.y - a_box.low.y, a_box.high.z - a_box.low.z });
		}
		double Bulk(const Box& a_box)
		{
			return (a_box.high.x - a_box.low.x) * (a_box.high.y - a_box.low.y) * (a_box.high.z - a_box.low.z);
		}

		struct Read
		{
			std::vector<Thing> things;  // with a reference asked about that one is the first
			int                unread{ 0 };
		};

		void Compare(const Thing& a_one, const Thing& a_two, double a_min, Result& a_out)
		{
			if (!a_one.box.Meets(a_two.box)) return;
			const bool twins = a_one.base == a_two.base && a_one.origin.GetDistance(a_two.origin) < 4.0f;
			auto       meeting = Meet(a_one.pieces, a_two.pieces, a_min);
			if (meeting.count == 0 && !twins) return;
			const auto&  lesser = Bulk(a_one.full) <= Bulk(a_two.full) ? a_one.full : a_two.full;
			const double thin = std::max(Thinnest(lesser), 1.0);
			a_out.found.push_back({ a_one.ref, -1, a_two.ref, meeting, std::min(meeting.depth / thin, 1.0), twins });
		}

		void Deepest(Result& a_out)
		{
			std::ranges::sort(a_out.found, std::greater{}, [](const Found& f) { return f.meeting.depth; });
		}
	}

	std::optional<Result> Find(RE::FormID a_ref, RE::NiPoint3 a_center, float a_radius, float a_minDepth)
	{
		if (!(a_radius > 0.0f) && !a_ref) return std::nullopt;
		// The shapes are copied on the thread of the game, the long work is done on this one.
		auto read = GameThreadDispatcher::GetSingleton()->RunSyncQuery<std::optional<Read>>("ReadShapes", [=]() -> std::optional<Read> {
			auto* world = World();
			if (!world) return std::nullopt;
			Read                out;
			Box                 nearby;
			RE::BSReadLockGuard lock(world->worldLock);
			if (a_ref) {
				Box all;
				all.Add({}, 1e9);
				auto thing = ReadThing(ObjectHandle::ResolveRefrByIdOnGameThread(a_ref), all);
				if (!thing || thing->pieces.empty()) return std::nullopt;
				nearby = thing->box;
				out.unread = thing->unread;
				out.things.push_back(std::move(*thing));
			} else {
				nearby.Add(ToVec(a_center), a_radius);
			}
			auto others = ReadAround(nearby, a_ref, out.unread);
			std::ranges::move(others, std::back_inserter(out.things));
			return out;
		});
		if (!read || !*read) return std::nullopt;
		const auto& things = (*read)->things;
		Result      out;
		out.unread = (*read)->unread;
		for (std::size_t i = 0; i < (a_ref ? 1 : things.size()); ++i) {
			for (std::size_t j = i + 1; j < things.size(); ++j) {
				if (!a_ref && things[i].building && things[j].building) {  // walls go into floors everywhere
					if (things[i].base != things[j].base || things[i].origin.GetDistance(things[j].origin) >= 4.0f) continue;
				}
				Compare(things[i], things[j], a_minDepth, out);
			}
		}
		Deepest(out);
		return out;
	}

	std::optional<Result> FindInCapsules(std::vector<Piece> a_capsules, std::vector<RE::FormID> a_ignore, float a_minDepth)
	{
		Box nearby;
		for (const auto& capsule : a_capsules) {
			nearby.Add(capsule.box.low);
			nearby.Add(capsule.box.high);
		}
		if (nearby.Empty()) return std::nullopt;
		auto read = GameThreadDispatcher::GetSingleton()->RunSyncQuery<std::optional<Read>>("ReadShapes", [nearby]() -> std::optional<Read> {
			auto* world = World();
			if (!world) return std::nullopt;
			Read                out;
			RE::BSReadLockGuard lock(world->worldLock);
			out.things = ReadAround(nearby, 0, out.unread);
			return out;
		});
		if (!read || !*read) return std::nullopt;
		Result out;
		out.unread = (*read)->unread;
		for (const auto& thing : (*read)->things) {
			if (std::ranges::contains(a_ignore, thing.ref)) continue;
			for (std::size_t i = 0; i < a_capsules.size(); ++i) {
				auto meeting = Meet({ a_capsules[i] }, thing.pieces, a_minDepth);
				if (meeting.count == 0) continue;
				out.found.push_back({ 0, static_cast<int>(i), thing.ref, meeting, std::min(meeting.depth / (2.0 * a_capsules[i].radius), 1.0), false });
			}
		}
		Deepest(out);
		return out;
	}
}
