#include "Runtime/PluginRegistry.h"

#include <Windows.h>
#include <algorithm>
#include <cstring>

namespace SPF::Runtime
{
	namespace
	{
		bool API_RegisterPlugin(const char* a_pluginId, const char* a_version)
		{
			if (!a_pluginId || !*a_pluginId) return false;
			return PluginRegistry::GetSingleton()->RegisterPlugin(
				a_pluginId,
				(a_version && *a_version) ? a_version : "0.1.0");
		}

		bool API_RegisterCommand(
			const char*         a_pluginId,
			const char*         a_commandName,
			const char*         a_doc,
			const char*         a_signatureJson,
			SPF_CommandCallback a_callback,
			void*               a_userData)
		{
			if (!a_pluginId || !*a_pluginId || !a_commandName || !*a_commandName || !a_callback) {
				return false;
			}
			return PluginRegistry::GetSingleton()->RegisterCommand(
				a_pluginId,
				a_commandName,
				a_doc ? a_doc : "",
				(a_signatureJson && *a_signatureJson) ? a_signatureJson : "{}",
				a_callback,
				a_userData);
		}

		bool API_EmitEvent(const char* a_eventName, const char* a_source, const char* a_payloadJson)
		{
			if (!a_eventName || !*a_eventName) return false;
			PluginRegistry::GetSingleton()->EmitHostEvent(
				a_eventName,
				(a_source && *a_source) ? a_source : "external_plugin",
				(a_payloadJson && *a_payloadJson) ? a_payloadJson : "{}");
			return true;
		}

		bool API_IsRuntimeReady()
		{
			return PluginRegistry::GetSingleton()->IsHostRuntimeReady();
		}

		const SPF_PluginApiV1 kApiV1{
			SPF_PLUGIN_API_VERSION,
			&API_RegisterPlugin,
			&API_RegisterCommand,
			&API_EmitEvent,
			&API_IsRuntimeReady
		};
	}

	PluginRegistry* PluginRegistry::GetSingleton()
	{
		static PluginRegistry instance;
		return &instance;
	}

	void PluginRegistry::SetHostHooks(EventEmitterFn a_emitter, ReadyQueryFn a_readyFn)
	{
		std::scoped_lock lk(mutex_);
		emitter_ = std::move(a_emitter);
		readyFn_ = std::move(a_readyFn);
	}

	bool PluginRegistry::RegisterPlugin(const std::string& a_id, const std::string& a_version)
	{
		if (a_id.empty()) return false;
		std::scoped_lock lk(mutex_);
		auto&            entry = plugins_[a_id];
		entry.id = a_id;
		entry.version = a_version.empty() ? "0.1.0" : a_version;
		return true;
	}

	bool PluginRegistry::RegisterCommand(
		const std::string&  a_pluginId,
		const std::string&  a_commandName,
		const std::string&  a_doc,
		const std::string&  a_signatureJson,
		SPF_CommandCallback a_callback,
		void*               a_userData)
	{
		if (a_pluginId.empty() || a_commandName.empty() || !a_callback) return false;

		std::scoped_lock lk(mutex_);
		auto&            plugin = plugins_[a_pluginId];
		if (plugin.id.empty()) {
			plugin.id = a_pluginId;
			plugin.version = "0.1.0";
		}

		NativeCommandInfo cmd{ a_commandName, a_doc, a_signatureJson.empty() ? "{}" : a_signatureJson, a_callback, a_userData };
		for (auto& existing : plugin.commands) {
			if (existing.name == a_commandName) {
				existing = std::move(cmd);
				return true;
			}
		}
		plugin.commands.push_back(std::move(cmd));
		return true;
	}

	std::pair<bool, std::string> PluginRegistry::InvokeCommand(
		const std::string& a_pluginId,
		const std::string& a_commandName,
		const std::string& a_argsJson) const
	{
		SPF_CommandCallback cb = nullptr;
		void*               userData = nullptr;

		{
			std::scoped_lock lk(mutex_);
			const auto       pit = plugins_.find(a_pluginId);
			if (pit == plugins_.end()) {
				return { false, R"({"error":"Plugin not registered"})" };
			}
			for (const auto& cmd : pit->second.commands) {
				if (cmd.name == a_commandName) {
					cb = cmd.callback;
					userData = cmd.userData;
					break;
				}
			}
		}

		if (!cb) {
			return { false, R"({"error":"Command not found"})" };
		}

		std::vector<char> outBuf(65536, '\0');
		const char*       args = a_argsJson.empty() ? "{}" : a_argsJson.c_str();
		const bool        ok = cb(args, outBuf.data(), static_cast<std::uint32_t>(outBuf.size()), userData);
		outBuf.back() = '\0';
		if (std::strlen(outBuf.data()) + 1 >= outBuf.size()) {
			return { false, R"({"error":"The answer does not fit in 64 KB"})" };
		}
		return { ok, std::string(outBuf.data()) };
	}

	std::vector<NativePluginInfo> PluginRegistry::ListPlugins() const
	{
		std::scoped_lock              lk(mutex_);
		std::vector<NativePluginInfo> out;
		out.reserve(plugins_.size());
		for (const auto& [_, info] : plugins_) {
			out.push_back(info);
		}
		std::sort(out.begin(), out.end(), [](const NativePluginInfo& a, const NativePluginInfo& b) {
			return a.id < b.id;
		});
		return out;
	}

	void PluginRegistry::EmitHostEvent(const char* a_name, const char* a_source, const char* a_payloadJson) const
	{
		EventEmitterFn fn;
		{
			std::scoped_lock lk(mutex_);
			fn = emitter_;
		}
		if (fn) {
			fn(a_name, a_source, a_payloadJson);
		}
	}

	bool PluginRegistry::IsHostRuntimeReady() const
	{
		ReadyQueryFn fn;
		{
			std::scoped_lock lk(mutex_);
			fn = readyFn_;
		}
		return fn ? fn() : false;
	}

	const SPF_PluginApiV1* PluginRegistry::GetApiV1() const noexcept
	{
		return &kApiV1;
	}

	std::vector<OptionalPluginProbe> PluginRegistry::ProbeOptionalSkyrimPlugins() const
	{
		struct Target
		{
			const char*    name;
			const wchar_t* dll;
			const char*    dllUtf8;
		};
		static constexpr Target kTargets[] = {
			{ "PapyrusExtenderSSE", L"po3_PapyrusExtender.dll", "po3_PapyrusExtender.dll" },
			{ "PapyrusUtil", L"PapyrusUtil.dll", "PapyrusUtil.dll" },
			{ "TrueHUD", L"TrueHUD.dll", "TrueHUD.dll" }
		};

		std::vector<OptionalPluginProbe> out;
		out.reserve(3);
		for (const auto& t : kTargets) {
			out.push_back(OptionalPluginProbe{
				t.name,
				t.dllUtf8,
				::GetModuleHandleW(t.dll) != nullptr
			});
		}
		return out;
	}

	void PluginRegistry::ClearForTests()
	{
		std::scoped_lock lk(mutex_);
		plugins_.clear();
		emitter_ = {};
		readyFn_ = {};
	}
}
