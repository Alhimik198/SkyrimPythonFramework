#include "Core/Config.h"
#include "Core/Paths.h"
#include "Runtime/PythonLoader.h"

namespace
{
	void SetupBootstrapLogging()
	{
		auto logDir = SKSE::log::log_directory();
		if (!logDir) {
			return;
		}
		std::error_code ec;
		std::filesystem::create_directories(*logDir, ec);
		const auto logPath = *logDir / L"SkyrimPythonFramework.log";

		auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(logPath.string(), true);
		auto log = std::make_shared<spdlog::logger>("spf_bootstrap", std::move(sink));
		log->set_level(spdlog::level::info);
		log->flush_on(spdlog::level::info);
		log->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] %v");

		spdlog::set_default_logger(std::move(log));
	}

	void CloseBootstrapLogging()
	{
		if (auto def = spdlog::default_logger()) {
			def->flush();
		}
		spdlog::set_default_logger(nullptr);
		spdlog::drop_all();
	}

	std::filesystem::path FindCoreDll()
	{
		const auto pluginDir = SPF::Core::Paths::GetPluginDllDir();
		const std::array<std::filesystem::path, 3> candidates{
			pluginDir / L"SkyrimPythonFramework" / L"SkyrimPythonFrameworkCore.dll",
			SPF::Core::Paths::GetDataRootDir() / L"SkyrimPythonFrameworkCore.dll",
			pluginDir / L"SkyrimPythonFrameworkCore.dll"
		};

		std::error_code ec;
		for (const auto& candidate : candidates) {
			if (!candidate.empty() && std::filesystem::is_regular_file(candidate, ec)) {
				return candidate;
			}
		}
		return {};
	}
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
	SKSE::Init(a_skse, SKSE::InitInfo{ .log = false });
	SetupBootstrapLogging();

	SPF::Core::ConfigManager::GetSingleton()->Load();
	const auto cfg = SPF::Core::ConfigManager::GetSingleton()->Get();

	logger::info(
		"The Elder Python Scrolls (SkyrimPythonFramework) v{} bootstrap loading (runtime {})",
		SPF_VERSION_STRING,
		REL::Module::get().version().string());

	if (!cfg.enabled) {
		logger::info("SkyrimPythonFramework disabled in INI (enabled = false); Core DLL not loaded.");
		return true;
	}

	const auto install = SPF::Runtime::PythonLoader::ResolvePythonHome(cfg);
	if (!install.valid) {
		logger::error("Bootstrap aborted safely (SKSE OK): {}", install.errorMessage);
		return true;
	}

	std::string preloadError;
	if (!SPF::Runtime::PythonLoader::PreloadPythonDll(install, preloadError)) {
		logger::error("Bootstrap aborted safely (SKSE OK): {}", preloadError);
		return true;
	}

	logger::info(
		"Bootstrap preloaded '{}' (source: {})",
		SPF::Core::Paths::PathToUtf8(install.dllPath),
		install.sourceLabel);

	const auto corePath = FindCoreDll();
	if (corePath.empty()) {
		logger::error(
			"SkyrimPythonFrameworkCore.dll not found under '{}'; Core runtime disabled.",
			SPF::Core::Paths::PathToUtf8(SPF::Core::Paths::GetPluginDllDir() / L"SkyrimPythonFramework"));
		return true;
	}

	HMODULE coreMod = LoadLibraryExW(
		corePath.c_str(),
		nullptr,
		LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
	if (!coreMod) {
		coreMod = LoadLibraryW(corePath.c_str());
	}
	if (!coreMod) {
		logger::error(
			"Failed to load '{}' (Win32 error {}); Core runtime disabled.",
			SPF::Core::Paths::PathToUtf8(corePath),
			GetLastError());
		return true;
	}

	using CoreInitFn = bool (*)(const SKSE::LoadInterface*);
	const auto coreInit = reinterpret_cast<CoreInitFn>(GetProcAddress(coreMod, "SPF_CoreInit"));
	if (!coreInit) {
		logger::error("Missing SPF_CoreInit export in '{}'.", SPF::Core::Paths::PathToUtf8(corePath));
		return true;
	}

	logger::info("Handing off SKSE init to '{}'", SPF::Core::Paths::PathToUtf8(corePath));
	CloseBootstrapLogging();

	return coreInit(a_skse);
}
