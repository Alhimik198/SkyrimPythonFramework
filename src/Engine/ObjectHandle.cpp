#include "Engine/ObjectHandle.h"
#include "Core/SessionManager.h"

namespace SPF::Engine
{
	namespace
	{
		std::optional<RE::FormID> ParseHexFormId(std::string_view a_hex)
		{
			if (a_hex.starts_with("0x") || a_hex.starts_with("0X")) {
				a_hex.remove_prefix(2);
			}
			if (a_hex.empty()) return std::nullopt;
			RE::FormID id = 0;
			const auto [ptr, ec] = std::from_chars(a_hex.data(), a_hex.data() + a_hex.size(), id, 16);
			if (ec != std::errc{} || ptr != a_hex.data() + a_hex.size()) return std::nullopt;
			return id;
		}
	}

	RE::TESForm* ObjectHandle::ResolveFormOnGameThread(SafeFormHandle a_handle)
	{
		if (a_handle.formId == 0) return nullptr;
		if (a_handle.generation != 0 && a_handle.generation != Core::SessionManager::GetSingleton()->Generation()) {
			return nullptr;
		}
		return RE::TESForm::LookupByID(a_handle.formId);
	}

	RE::TESForm* ObjectHandle::ResolveFormByIdOnGameThread(RE::FormID a_formId)
	{
		if (a_formId == 0) return nullptr;
		return RE::TESForm::LookupByID(a_formId);
	}

	RE::Actor* ObjectHandle::ResolveActorOnGameThread(SafeActorHandle a_handle)
	{
		if (a_handle.generation != 0 && a_handle.generation != Core::SessionManager::GetSingleton()->Generation()) {
			return nullptr;
		}
		if (a_handle.refHandle) {
			if (auto ptr = a_handle.refHandle.get(); ptr) {
				if (auto* actor = ptr->As<RE::Actor>(); actor && !actor->IsDeleted()) {
					return actor;
				}
			}
		}
		return ResolveActorByIdOnGameThread(a_handle.formId);
	}

	RE::Actor* ObjectHandle::ResolveActorByIdOnGameThread(RE::FormID a_formId)
	{
		if (a_formId == 0) return nullptr;
		if (a_formId == 0x14) {
			return RE::PlayerCharacter::GetSingleton();
		}
		auto* form = RE::TESForm::LookupByID(a_formId);
		auto* actor = form ? form->As<RE::Actor>() : nullptr;
		if (!actor || actor->IsDeleted()) return nullptr;
		return actor;
	}

	RE::TESObjectREFR* ObjectHandle::ResolveRefrByIdOnGameThread(RE::FormID a_formId)
	{
		if (a_formId == 0) return nullptr;
		if (a_formId == 0x14) {
			return RE::PlayerCharacter::GetSingleton();
		}
		auto* form = RE::TESForm::LookupByID(a_formId);
		auto* refr = form ? form->As<RE::TESObjectREFR>() : nullptr;
		if (!refr || refr->IsDeleted()) return nullptr;
		return refr;
	}

	SafeFormHandle ObjectHandle::MakeFormHandle(RE::FormID a_formId)
	{
		return SafeFormHandle{
			a_formId,
			Core::SessionManager::GetSingleton()->Generation()
		};
	}

	SafeActorHandle ObjectHandle::MakeActorHandle(RE::Actor* a_actor)
	{
		if (!a_actor) return {};
		return SafeActorHandle{
			a_actor->GetFormID(),
			a_actor->CreateRefHandle(),
			Core::SessionManager::GetSingleton()->Generation()
		};
	}

	FormIdentity ObjectHandle::DescribeFormOnGameThread(const RE::TESForm* a_form)
	{
		FormIdentity out;
		if (!a_form) return out;

		out.formId = a_form->GetFormID();
		out.formType = static_cast<std::uint8_t>(a_form->GetFormType());
		if (const auto* edid = a_form->GetFormEditorID(); edid) {
			out.editorId = edid;
		}
		if (const char* nm = a_form->GetName(); nm) {
			out.name = nm;
		}
		if (const auto* file = a_form->GetFile(0); file && file->GetFilename().data()) {
			out.pluginName = std::string(file->GetFilename());
			out.localFormId = a_form->GetLocalFormID();
		} else {
			out.pluginName = "Dynamic";
			out.localFormId = out.formId;
		}
		return out;
	}

	std::string ObjectHandle::MakeStableFormKey(const RE::TESForm* a_form)
	{
		if (!a_form) return {};
		const auto id = DescribeFormOnGameThread(a_form);
		return std::format("{}|0x{:08X}", id.pluginName, id.localFormId);
	}

	RE::TESForm* ObjectHandle::ResolveStableFormKeyOnGameThread(std::string_view a_key)
	{
		const auto bar = a_key.find('|');
		if (bar == std::string_view::npos) return nullptr;
		const auto plugin = a_key.substr(0, bar);
		const auto idOpt = ParseHexFormId(a_key.substr(bar + 1));
		if (!idOpt) return nullptr;

		if (plugin == "Dynamic") {
			return RE::TESForm::LookupByID(*idOpt);
		}
		if (auto* dh = RE::TESDataHandler::GetSingleton(); dh) {
			return dh->LookupForm(*idOpt, plugin);
		}
		return nullptr;
	}
}
