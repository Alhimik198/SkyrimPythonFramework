#include "Engine/Catalog.h"

#include "Engine/GameThreadDispatcher.h"

#include <DirectXPackedVector.h>

namespace SPF::Engine::Catalog
{
	namespace
	{
		constexpr std::array kTypes{ RE::FormType::Static, RE::FormType::MovableStatic, RE::FormType::Furniture, RE::FormType::Container,
			RE::FormType::Door, RE::FormType::Light, RE::FormType::Tree, RE::FormType::Flora, RE::FormType::Activator, RE::FormType::Misc,
			RE::FormType::Weapon, RE::FormType::Armor, RE::FormType::Book, RE::FormType::AlchemyItem, RE::FormType::Ingredient,
			RE::FormType::SoulGem, RE::FormType::Scroll };

		constexpr std::uint32_t kMarkerFlag = 1u << 23;

		std::string Text(const char* a_text) { return a_text ? a_text : ""; }

		std::string ModelOf(const RE::TESForm* a_form)
		{
			const auto* model = a_form->As<RE::TESModel>();
			auto        path = model ? Text(model->GetModel()) : "";
			if (path.empty()) {  // what is worn has its model for the ground elsewhere
				if (const auto* worn = a_form->As<RE::TESBipedModelForm>(); worn) path = Text(worn->worldModels[RE::SEXES::kMale].GetModel());
			}
			return path;
		}

		// The game forgets the editor ids of most kinds; po3's Tweaks keeps them and tells them.
		std::string EditorId(const RE::TESForm* a_form)
		{
			if (auto own = Text(a_form->GetFormEditorID()); !own.empty()) return own;
			using Tell = const char* (*)(std::uint32_t);
			static const auto tell = [] {
				const auto lib = ::GetModuleHandleW(L"po3_Tweaks.dll");
				return lib ? reinterpret_cast<Tell>(::GetProcAddress(lib, "GetFormEditorID")) : nullptr;
			}();
			return tell ? Text(tell(a_form->GetFormID())) : "";
		}

		struct Extent
		{
			RE::NiPoint3 low{ 1e9f, 1e9f, 1e9f }, high{ -1e9f, -1e9f, -1e9f };

			std::vector<RE::NiPoint3> points;

			void Add(const RE::NiPoint3& a_p)
			{
				points.push_back(a_p);
				low = { std::min(low.x, a_p.x), std::min(low.y, a_p.y), std::min(low.z, a_p.z) };
				high = { std::max(high.x, a_p.x), std::max(high.y, a_p.y), std::max(high.z, a_p.z) };
			}
			bool Good() const { return high.x > low.x && high.y > low.y && high.z >= low.z && (high - low).Length() < 50000.0f; }
		};

		// Positions come first in a vertex: three floats, or three halves in the short form.
		bool AddVertices(RE::BSGeometry* a_shape, const RE::NiTransform& a_at, Extent& a_out)
		{
			using Vertex = RE::BSGraphics::Vertex;
			auto*       tri = a_shape->AsTriShape();
			const auto* data = tri ? a_shape->GetGeometryRuntimeData().rendererData : nullptr;
			const auto  count = tri ? tri->GetTrishapeRuntimeData().vertexCount : 0;
			if (!data || !data->rawVertexData || !count) return false;
			auto          desc = data->vertexDesc;
			std::uint32_t room = desc.GetSize();
			const auto    stride = room;
			if (desc.HasFlag(Vertex::VF_UV)) room = std::min(room, desc.GetAttributeOffset(Vertex::VA_TEXCOORD0));
			const bool full = desc.HasFlag(Vertex::VF_FULLPREC) || room >= 16;
			if (stride < (full ? 12u : 8u)) return false;
			for (std::uint32_t i = 0; i < count; ++i) {
				const auto*  raw = data->rawVertexData + static_cast<std::size_t>(i) * stride;
				RE::NiPoint3 p;
				if (full) {
					std::memcpy(&p, raw, sizeof(p));
				} else {
					std::array<DirectX::PackedVector::HALF, 3> h;
					std::memcpy(h.data(), raw, sizeof(h));
					p = { DirectX::PackedVector::XMConvertHalfToFloat(h[0]), DirectX::PackedVector::XMConvertHalfToFloat(h[1]), DirectX::PackedVector::XMConvertHalfToFloat(h[2]) };
				}
				if (std::isfinite(p.x + p.y + p.z)) a_out.Add(a_at * p);
			}
			return true;
		}

		void Walk(RE::NiAVObject* a_object, const RE::NiTransform& a_at, Extent& a_solid, Extent& a_glow, int a_depth = 0)
		{
			if (!a_object || a_depth > 32 || a_object->GetFlags().all(RE::NiAVObject::Flag::kHidden)) return;
			const std::string_view name = a_object->name.empty() ? "" : a_object->name.c_str();
			if (name.starts_with("EditorMarker")) return;
			if (auto* shape = a_object->AsGeometry(); shape) {
				const auto& runtime = shape->GetGeometryRuntimeData();
				const bool  glow = netimmerse_cast<RE::BSEffectShaderProperty*>(runtime.shaderProperty.get()) != nullptr;
				AddVertices(shape, a_at, glow ? a_glow : a_solid);
			} else if (auto* node = a_object->AsNode(); node) {
				for (auto& child : node->GetChildren()) {
					if (child) Walk(child.get(), a_at * child->local, a_solid, a_glow, a_depth + 1);
				}
			}
		}

		std::vector<Entry> Collect()
		{
			std::vector<Entry> out;
			auto*              data = RE::TESDataHandler::GetSingleton();
			auto*              vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			auto*              policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
			if (!data) return out;
			const auto scripted = [&](const RE::TESForm* a_form) {
				if (!policy) return false;
				const auto handle = policy->GetHandleForObject(static_cast<RE::VMTypeID>(a_form->GetFormType()), a_form);
				if (handle == policy->EmptyHandle()) return false;
				RE::BSSpinLockGuard lk(vm->attachedScriptsLock);
				const auto          found = vm->attachedScripts.find(handle);
				return found != vm->attachedScripts.end() && !found->second.empty();
			};
			for (const auto type : kTypes) {
				for (auto* form : data->GetFormArray(type)) {
					const auto* object = form && !form->IsDeleted() && !form->IsDynamicForm() ? form->As<RE::TESBoundObject>() : nullptr;
					if (!object) continue;
					Entry e{ .id = form->GetFormID(), .type = static_cast<std::uint32_t>(type), .model = ModelOf(form) };
					if (e.model.empty()) continue;
					e.name = Text(form->GetName());
					e.editorId = EditorId(form);
					if (const auto* file = form->GetFile(0); file) e.plugin = std::string(file->GetFilename());
					e.scripted = scripted(form);
					e.marker = type == RE::FormType::Static && (form->GetFormFlags() & kMarkerFlag) != 0;
					if (const auto* light = form->As<RE::TESObjectLIGH>(); light) e.carried = light->CanBeCarried();
					const auto& b = object->boundData;
					e.box = { static_cast<float>(b.boundMin.x), static_cast<float>(b.boundMin.y), static_cast<float>(b.boundMin.z),
						static_cast<float>(b.boundMax.x), static_cast<float>(b.boundMax.y), static_cast<float>(b.boundMax.z) };
					out.push_back(std::move(e));
				}
			}
			return out;
		}
	}

	std::optional<std::vector<Entry>> ListPlaceable()
	{
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<std::vector<Entry>>("ListPlaceable", [] { return Collect(); });
	}

	std::optional<Shape> Measure(RE::FormID a_id)
	{
		auto found = GameThreadDispatcher::GetSingleton()->RunSyncQuery<std::optional<Shape>>("MeasureModel", [a_id]() -> std::optional<Shape> {
			const auto* form = RE::TESForm::LookupByID(a_id);
			auto        path = form ? ModelOf(form) : "";
			if (path.empty()) return std::nullopt;
			if (path.size() > 7 && _strnicmp(path.c_str(), "meshes", 6) == 0) path.erase(0, 7);
			RE::NiPointer<RE::NiNode> root;
			if (RE::BSModelDB::Demand(path.c_str(), root, {}) != RE::BSResource::ErrorCode::kNone || !root) return std::nullopt;
			Extent solid, glow;
			// The game puts the pose of the reference in the place of the root's own.
			Walk(root.get(), RE::NiTransform{}, solid, glow);
			const auto& e = solid.Good() ? solid : glow;
			if (!e.Good()) return std::nullopt;
			Shape out;
			out.box = { e.low.x, e.low.y, e.low.z, e.high.x, e.high.y, e.high.z };
			const float  from = e.high.z - (e.high.z - e.low.z) / 3.0f;
			RE::NiPoint3 sum;
			float        count = 0.0f;
			for (const auto& p : e.points) {
				if (p.z >= from) sum += p, count += 1.0f;
			}
			if (count > 0.0f) out.upper = { sum.x / count, sum.y / count };
			if (form->Is(RE::FormType::Furniture)) {
				if (const auto* node = RE::BSFurnitureMarkerNode::FindBSFurnitureMarkerNode(root.get()); node) {
					for (const auto& m : node->markers) {
						if (out.places.size() >= 32) break;
						out.places.push_back({ m.offset.x, m.offset.y, m.offset.z, m.heading, static_cast<float>(m.animationType.underlying()) });
					}
				}
			}
			return out;
		});
		return found ? *found : std::nullopt;
	}
}
