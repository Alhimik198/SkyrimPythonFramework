#pragma once

#include "SDK/SpfPluginApi.h"

#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace SPF::Runtime
{
	struct NativeCommandInfo
	{
		std::string         name;
		std::string         doc;
		std::string         signatureJson;
		SPF_CommandCallback callback{ nullptr };
		void*               userData{ nullptr };
	};

	struct NativePluginInfo
	{
		std::string                    id;
		std::string                    version;
		std::vector<NativeCommandInfo> commands;
	};

	struct OptionalPluginProbe
	{
		std::string name;
		std::string dllName;
		bool        loaded{ false };
	};

	class PluginRegistry
	{
	public:
		using EventEmitterFn = std::function<void(const char*, const char*, const char*)>;
		using ReadyQueryFn = std::function<bool()>;

		static PluginRegistry* GetSingleton();

		void SetHostHooks(EventEmitterFn a_emitter, ReadyQueryFn a_readyFn);

		bool RegisterPlugin(const std::string& a_id, const std::string& a_version);
		bool RegisterCommand(
			const std::string&  a_pluginId,
			const std::string&  a_commandName,
			const std::string&  a_doc,
			const std::string&  a_signatureJson,
			SPF_CommandCallback a_callback,
			void*               a_userData);

		std::pair<bool, std::string> InvokeCommand(
			const std::string& a_pluginId,
			const std::string& a_commandName,
			const std::string& a_argsJson) const;

		std::vector<NativePluginInfo>    ListPlugins() const;
		void                             EmitHostEvent(const char* a_name, const char* a_source, const char* a_payloadJson) const;
		bool                             IsHostRuntimeReady() const;
		const SPF_PluginApiV1*           GetApiV1() const noexcept;
		std::vector<OptionalPluginProbe> ProbeOptionalSkyrimPlugins() const;
		void                             ClearForTests();

	private:
		PluginRegistry() = default;

		mutable std::mutex                             mutex_;
		std::unordered_map<std::string, NativePluginInfo> plugins_;
		EventEmitterFn                                 emitter_;
		ReadyQueryFn                                   readyFn_;
	};
}
