#include "Engine/Inspect.h"

#include "Engine/GameThreadDispatcher.h"
#include "Engine/ObjectHandle.h"
#include "Engine/Observe.h"

// The way to see what Base Object Swapper does and the light and sound data of a reference are adapted
// from Krypton (Copyright (C) 2026 Alhimik).

namespace SPF::Engine::Inspect
{
	namespace
	{
		using Json = nlohmann::json;

		std::optional<Json> Ask(const char* a_tag, std::function<std::optional<Json>()> a_fn)
		{
			auto res = GameThreadDispatcher::GetSingleton()->RunSyncQuery<std::optional<Json>>(a_tag, std::move(a_fn));
			return res ? std::move(*res) : std::nullopt;
		}

		Json At(const RE::NiPoint3& a_p) { return { { "x", a_p.x }, { "y", a_p.y }, { "z", a_p.z } }; }

		std::string Text(const char* a_text) { return a_text ? a_text : ""; }

		Json Form(const RE::TESForm* a_form)
		{
			if (!a_form) return nullptr;
			const auto  id = ObjectHandle::DescribeFormOnGameThread(a_form);
			const auto* model = a_form->As<RE::TESModel>();
			return { { "form_id", id.formId }, { "form_type", id.formType }, { "name", id.name }, { "editor_id", id.editorId },
				{ "plugin", id.pluginName }, { "local_form_id", id.localFormId }, { "model", model ? Text(model->GetModel()) : "" } };
		}

		Json Ref(RE::TESObjectREFR* a_ref)
		{
			if (!a_ref) return nullptr;
			auto        out = Form(a_ref);
			const auto* base = a_ref->GetBaseObject();
			const auto* model = base ? base->As<RE::TESModel>() : nullptr;
			out["name"] = Text(a_ref->GetDisplayFullName());
			out["base_form_id"] = base ? base->GetFormID() : 0;
			out["base_editor_id"] = base ? Text(base->GetFormEditorID()) : "";
			out["model"] = model ? Text(model->GetModel()) : "";
			out["pos"] = At(a_ref->GetPosition());
			const auto* cell = a_ref->GetParentCell();
			if (!cell) cell = a_ref->GetSaveParentCell();
			out["cell_form_id"] = cell ? cell->GetFormID() : 0;
			out["cell"] = cell ? Text(cell->GetName()) : "";
			out["is_disabled"] = a_ref->IsDisabled();
			out["is_deleted"] = a_ref->IsDeleted();
			out["is_loaded"] = a_ref->Is3DLoaded();
			return out;
		}

		Json Ref(const RE::ObjectRefHandle& a_handle) { return Ref(a_handle.get().get()); }

		// ------------------------------------------------------------------
		// Base Object Swapper
		// ------------------------------------------------------------------
		struct Before
		{
			RE::FormID    base{ 0 };
			RE::NiPoint3  pos, angle;
			std::uint16_t scale{ 100 };
		};
		std::mutex                             g_lock;
		std::unordered_map<RE::FormID, Before> g_swapped;  // only those that were changed
		bool                                   g_watching{ false };

		struct InitItemHook
		{
			static void thunk(RE::TESObjectREFR* a_ref)
			{
				const auto look = [&] {
					const auto* base = a_ref->GetBaseObject();
					return Before{ base ? base->GetFormID() : 0, a_ref->GetPosition(), a_ref->GetAngle(), a_ref->GetReferenceRuntimeData().refScale };
				};
				if (!a_ref) return func(a_ref);
				const auto before = look();
				func(a_ref);
				const auto after = look();
				if (!before.base || (before.base == after.base && before.pos == after.pos && before.angle == after.angle && before.scale == after.scale)) return;
				std::scoped_lock lk(g_lock);
				g_swapped.try_emplace(a_ref->GetFormID(), before);  // the first one is what the plugin says
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		Json Plugins(const RE::TESForm* a_form)
		{
			auto        out = Json::array();
			const auto* files = a_form ? a_form->sourceFiles.array : nullptr;
			if (files) {
				for (const auto* file : *files) {
					if (file) out.push_back(std::string(file->GetFilename()));
				}
			}
			return out;
		}

		// ------------------------------------------------------------------
		// Links
		// ------------------------------------------------------------------
		// The library does not know REF_ACTIVATE_DATA: a handle and a delay in seconds. A word that is
		// not a handle finds nothing, so both are tried.
		Json Activated(const RE::REF_ACTIVATE_DATA* a_data)
		{
			if (!a_data) return nullptr;
			std::array<std::uint32_t, 2> words{};
			std::memcpy(words.data(), a_data, sizeof(words));
			for (std::size_t i = 0; i < 2; ++i) {
				RE::NiPointer<RE::TESObjectREFR> ref;
				if (!words[i] || !RE::LookupReferenceByHandle(words[i], ref) || !ref) continue;
				const auto delay = std::bit_cast<float>(words[1 - i]);
				return { { "ref", Ref(ref.get()) }, { "delay", std::isfinite(delay) && delay >= 0.0f && delay < 3600.0f ? delay : 0.0f } };
			}
			return nullptr;
		}

		Json Scripts(const RE::TESForm* a_form)
		{
			auto  out = Json::array();
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
			if (!a_form || !policy) return out;
			const auto handle = policy->GetHandleForObject(static_cast<RE::VMTypeID>(a_form->GetFormType()), a_form);
			if (handle == policy->EmptyHandle()) return out;
			RE::BSSpinLockGuard lk(vm->attachedScriptsLock);
			const auto          found = vm->attachedScripts.find(handle);
			if (found == vm->attachedScripts.end()) return out;
			for (const auto& script : found->second) {
				const auto* type = script ? script->GetTypeInfo() : nullptr;
				if (type) out.push_back(Text(type->GetName()));
			}
			return out;
		}

		Json Aliases(RE::TESObjectREFR* a_ref)
		{
			auto        out = Json::array();
			const auto* extra = a_ref->extraList.GetByType<RE::ExtraAliasInstanceArray>();
			if (!extra) return out;
			RE::BSReadLockGuard lk(extra->lock);
			for (const auto* one : extra->aliases) {
				if (!one || !one->quest) continue;
				out.push_back({ { "quest", Form(one->quest) }, { "alias", one->alias ? Text(one->alias->aliasName.c_str()) : "" },
					{ "alias_id", one->alias ? one->alias->aliasID : 0 }, { "is_running", one->quest->IsRunning() } });
			}
			return out;
		}

		// ------------------------------------------------------------------
		// Light and sound
		// ------------------------------------------------------------------
		const RE::BGSSoundDescriptorForm* SoundOf(RE::TESForm* a_base)
		{
			switch (a_base->GetFormType()) {
			case RE::FormType::Sound: return a_base->As<RE::TESSound>()->descriptor;
			case RE::FormType::Light: return a_base->As<RE::TESObjectLIGH>()->sound;
			case RE::FormType::Activator: return a_base->As<RE::TESObjectACTI>()->soundLoop;
			case RE::FormType::Door: return a_base->As<RE::TESObjectDOOR>()->loopSound;
			case RE::FormType::MovableStatic: return a_base->As<RE::BGSMovableStatic>()->soundLoop;
			case RE::FormType::Hazard: return a_base->As<RE::BGSHazard>()->data.sound;
			default: return nullptr;
			}
		}

		Json Light(const RE::TESObjectREFR* a_ref, const RE::TESObjectLIGH* a_base)
		{
			using Flags = RE::TES_LIGHT_FLAGS;
			auto  pos = a_ref->GetPosition();
			float radius = static_cast<float>(a_base->data.radius);
			if (const auto* extra = a_ref->extraList.GetByType<RE::ExtraRadius>(); extra) radius = std::max(1.0f, radius + extra->radius);
			radius *= std::max(a_ref->GetScale(), 0.05f);
			bool shines = false;
			if (const auto* extra = a_ref->extraList.GetByType<RE::ExtraLight>(); extra && extra->lightData && extra->lightData->light) {
				const auto* light = extra->lightData->light.get();
				shines = !light->GetAppCulled();
				if (const float real = light->GetLightRuntimeData().radius.x; real > 1.0f) radius = real;
				if (light->world.translate.Length() > 0.1f) pos = light->world.translate;
			}
			const auto& flags = a_base->data.flags;
			const char* shadow = flags.any(Flags::kOmniShadow) ? "omni" : flags.any(Flags::kHemiShadow) ? "hemisphere" : flags.any(Flags::kSpotShadow) ? "spot" : "";
			return { { "pos", At(pos) }, { "radius", radius }, { "fade", a_base->fade },
				{ "color", { a_base->data.color.red, a_base->data.color.green, a_base->data.color.blue } }, { "shadow", shadow },
				{ "flickers", flags.any(Flags::kFlicker, Flags::kFlickerSlow, Flags::kPulse, Flags::kPulseSlow) },
				{ "is_negative", flags.any(Flags::kNegative) }, { "is_off_by_default", flags.any(Flags::kOffByDefault) }, { "is_on", shines } };
		}
	}

	void Install()
	{
		if (g_watching || !::GetModuleHandleW(L"po3_BaseObjectSwapper.dll")) return;
		// Its own hook is in place by now, so this one is around it.
		REL::Relocation<std::uintptr_t> table{ RE::TESObjectREFR::VTABLE[0] };
		InitItemHook::func = *reinterpret_cast<const std::uintptr_t*>(table.address() + 0x13 * sizeof(void*));
		table.write_vfunc(0x13, InitItemHook::thunk);
		g_watching = true;
		logger::info("[Inspect] Watching Base Object Swapper.");
	}

	std::optional<Json> GetOrigin(RE::FormID a_id)
	{
		return Ask("GetOrigin", [a_id]() -> std::optional<Json> {
			auto* form = ObjectHandle::ResolveFormByIdOnGameThread(a_id);
			if (!form) return std::nullopt;
			auto* ref = form->As<RE::TESObjectREFR>();
			auto* base = ref ? ref->GetBaseObject() : nullptr;
			Json  out{ { "form", ref ? Ref(ref) : Form(form) }, { "plugins", Plugins(form) }, { "base", Form(base) }, { "base_plugins", Plugins(base) },
				{ "swapped_from", nullptr }, { "is_moved_by_swapper", false }, { "knows_swaps", g_watching } };
			std::scoped_lock lk(g_lock);
			if (const auto it = g_swapped.find(a_id); ref && it != g_swapped.end()) {
				const auto& was = it->second;
				if (base && was.base != base->GetFormID()) out["swapped_from"] = Form(RE::TESForm::LookupByID(was.base));
				out["is_moved_by_swapper"] = was.pos != ref->GetPosition() || was.angle != ref->GetAngle() || was.scale != ref->GetReferenceRuntimeData().refScale;
				out["plugin_pos"] = At(was.pos);
			}
			return out;
		});
	}

	std::optional<Json> GetLinks(RE::FormID a_id)
	{
		return Ask("GetLinks", [a_id]() -> std::optional<Json> {
			auto* ref = ObjectHandle::ResolveRefrByIdOnGameThread(a_id);
			if (!ref) return std::nullopt;
			constexpr std::size_t kMost = 64;  // of one sort: a marker may switch hundreds of things
			auto&                 extra = ref->extraList;
			const auto            many = [] { return Json::array(); };
			Json out{ { "ref", Ref(ref) }, { "enable_parent", nullptr }, { "enable_children", many() }, { "linked", many() }, { "linked_from", many() },
				{ "activate_parents", many() }, { "activate_children", many() }, { "leads_to", nullptr }, { "scripts", Scripts(ref) },
				{ "base_scripts", Scripts(ref->GetBaseObject()) }, { "aliases", Aliases(ref) } };
			const auto add = [&](const char* a_kind, Json a_item) {
				if (!a_item.is_null() && out[a_kind].size() < kMost) out[a_kind].push_back(std::move(a_item));
			};
			if (const auto* parent = extra.GetByType<RE::ExtraEnableStateParent>(); parent) {
				if (auto who = Ref(parent->parent); !who.is_null()) out["enable_parent"] = { { "ref", std::move(who) }, { "is_opposite", (parent->flags & 1) != 0 } };
			}
			if (auto* children = extra.GetByType<RE::ExtraEnableStateChildren>(); children) {
				for (const auto& child : children->children) add("enable_children", Ref(child));
			}
			if (const auto* links = extra.GetByType<RE::ExtraLinkedRef>(); links) {
				for (const auto& link : links->linkedRefs) {
					if (link.refr) add("linked", { { "keyword", Form(link.keyword) }, { "ref", Ref(link.refr) } });
				}
			}
			if (const auto* links = extra.GetByType<RE::ExtraLinkedRefChildren>(); links) {
				for (const auto& link : links->linkedChildren) {
					if (auto who = Ref(link.refr); !who.is_null()) add("linked_from", { { "keyword", Form(link.keyword) }, { "ref", std::move(who) } });
				}
			}
			if (auto* parents = extra.GetByType<RE::ExtraActivateRef>(); parents) {
				for (const auto* one : parents->parents) add("activate_parents", Activated(one));
			}
			if (auto* children = extra.GetByType<RE::ExtraActivateRefChildren>(); children) {
				for (const auto* one : children->children) add("activate_children", Activated(one));
			}
			if (const auto* door = extra.GetByType<RE::ExtraTeleport>(); door && door->teleportData) out["leads_to"] = Ref(door->teleportData->linkedDoor);
			return out;
		});
	}

	std::optional<Json> GetSources(RE::NiPoint3 a_center, float a_radius)
	{
		return Ask("GetSources", [a_center, a_radius]() -> std::optional<Json> {
			auto* tes = RE::TES::GetSingleton();
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (!tes || !player) return std::nullopt;
			Json       out{ { "lights", Json::array() }, { "sounds", Json::array() } };
			const auto reach = a_radius + a_center.GetDistance(player->GetPosition());  // the game counts from a reference
			tes->ForEachReferenceInRange(player, reach, [&](RE::TESObjectREFR* a_ref) {
				constexpr auto kNext = RE::BSContainer::ForEachResult::kContinue;
				auto*          base = a_ref && !a_ref->IsDeleted() ? a_ref->GetBaseObject() : nullptr;
				if (!base || a_ref->GetPosition().GetDistance(a_center) > a_radius) return kNext;
				if (const auto* light = base->As<RE::TESObjectLIGH>(); light && out["lights"].size() < 1000) {
					auto item = Light(a_ref, light);
					item["ref"] = Ref(a_ref);
					out["lights"].push_back(std::move(item));
				}
				if (const auto* sound = SoundOf(base); sound && out["sounds"].size() < 1000) {
					out["sounds"].push_back({ { "ref", Ref(a_ref) }, { "sound", Form(sound) } });
				}
				return kNext;
			});
			return out;
		});
	}

	std::optional<Json> GetNavmeshFacts(RE::NiPoint3 a_center, float a_radius) { return Observe::GetNavmeshFacts(a_center, a_radius); }
}
