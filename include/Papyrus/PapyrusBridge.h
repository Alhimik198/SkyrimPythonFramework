#pragma once

namespace SPF::Papyrus
{
	class PapyrusBridge
	{
	public:
		static bool RegisterNativeFunctions(RE::BSScript::IVirtualMachine* a_vm);
		static bool DispatchStaticCall(std::string a_scriptName, std::string a_funcName);
		static bool DispatchStaticCallEx(
			std::string a_scriptName,
			std::string a_funcName,
			std::string a_argsJson,
			std::string a_callId);
		static bool DispatchMethodCall(
			RE::FormID  a_formId,
			std::string a_scriptName,
			std::string a_funcName,
			std::string a_argsJson,
			std::string a_callId);
		static bool DispatchMethodCallByHandle(
			RE::VMHandle a_handle,
			std::string  a_scriptName,
			std::string  a_funcName,
			std::string  a_argsJson,
			std::string  a_callId);
		// Must be called ONLY on Skyrim's Game Thread.
		static void DispatchMethodOnGameThreadHandle(
			RE::VMHandle     a_handle,
			std::string_view a_scriptName,
			std::string_view a_funcName,
			std::string_view a_argsJson = "[]",
			std::string_view a_callId = {});
		static std::optional<std::string> GetPropertyJson(
			RE::FormID   a_formId,
			RE::VMHandle a_handle,
			std::string  a_scriptName,
			std::string  a_propName);
		static bool SetPropertyJson(
			RE::FormID   a_formId,
			RE::VMHandle a_handle,
			std::string  a_scriptName,
			std::string  a_propName,
			std::string  a_valueJson);
		static bool SendModEvent(
			std::string a_eventName,
			std::string a_strArg = "",
			float       a_numArg = 0.0f,
			RE::FormID  a_senderFormId = 0);

		// Chunk mailbox (>128-element Papyrus array / large JSON bypass)
		static std::int32_t             PushMailboxChunk(const std::string& a_channel, std::string a_chunk);
		static std::vector<std::string> GetMailboxChunks(const std::string& a_channel);
		static bool                     ClearMailboxChunks(const std::string& a_channel);
		static void                     ClearAllMailboxChunks();
	};
}
