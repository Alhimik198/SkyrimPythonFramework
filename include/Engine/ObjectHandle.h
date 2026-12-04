#pragma once

namespace SPF::Engine
{
	struct FormIdentity
	{
		RE::FormID    formId{ 0 };
		std::string   pluginName;
		RE::FormID    localFormId{ 0 };
		std::uint8_t  formType{ 0 };
		std::string   editorId;
		std::string   name;
	};

	struct SafeFormHandle
	{
		RE::FormID    formId{ 0 };
		std::uint64_t generation{ 0 };
	};

	struct SafeActorHandle
	{
		RE::FormID          formId{ 0 };
		RE::ObjectRefHandle refHandle{};
		std::uint64_t       generation{ 0 };
	};

	class ObjectHandle
	{
	public:
		// Must be called ONLY on Skyrim's Game Thread.
		static RE::TESForm*       ResolveFormOnGameThread(SafeFormHandle a_handle);
		static RE::TESForm*       ResolveFormByIdOnGameThread(RE::FormID a_formId);
		static RE::Actor*         ResolveActorOnGameThread(SafeActorHandle a_handle);
		static RE::Actor*         ResolveActorByIdOnGameThread(RE::FormID a_formId);
		static RE::TESObjectREFR* ResolveRefrByIdOnGameThread(RE::FormID a_formId);

		static SafeFormHandle  MakeFormHandle(RE::FormID a_formId);
		static SafeActorHandle MakeActorHandle(RE::Actor* a_actor);

		static FormIdentity DescribeFormOnGameThread(const RE::TESForm* a_form);
		static std::string  MakeStableFormKey(const RE::TESForm* a_form);
		static RE::TESForm* ResolveStableFormKeyOnGameThread(std::string_view a_key);
	};
}
