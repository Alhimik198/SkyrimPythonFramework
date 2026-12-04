#include "Runtime/PythonLoader.h"

#include "Core/Paths.h"

namespace SPF::Runtime
{
	namespace
	{
		bool HasPythonDll(const std::filesystem::path& a_dir)
		{
			std::error_code ec;
			return !a_dir.empty() && std::filesystem::is_regular_file(a_dir / L"python313.dll", ec);
		}

		PythonInstall BuildInstall(const std::filesystem::path& a_homeDir, std::string_view a_sourceLabel)
		{
			PythonInstall out;
			std::error_code ec;
			auto normalized = std::filesystem::weakly_canonical(a_homeDir, ec);
			out.homeDir = ec ? a_homeDir : normalized;
			out.dllPath = out.homeDir / L"python313.dll";
			out.sourceLabel = std::string(a_sourceLabel);

			if (const auto zipCandidate = out.homeDir / L"python313.zip";
				std::filesystem::is_regular_file(zipCandidate, ec)) {
				out.zipPath = zipCandidate;
			}
			if (const auto libCandidate = out.homeDir / L"Lib";
				std::filesystem::is_directory(libCandidate, ec)) {
				out.libDir = libCandidate;
			}
			if (const auto dllsCandidate = out.homeDir / L"DLLs";
				std::filesystem::is_directory(dllsCandidate, ec)) {
				out.dynLoadDir = dllsCandidate;
			}
			if (const auto spEmbedded = out.homeDir / L"site-packages";
				std::filesystem::is_directory(spEmbedded, ec)) {
				out.sitePackagesDir = spEmbedded;
			} else if (const auto spStandard = out.homeDir / L"Lib" / L"site-packages";
					   std::filesystem::is_directory(spStandard, ec)) {
				out.sitePackagesDir = spStandard;
			}

			out.valid = std::filesystem::is_regular_file(out.dllPath, ec);
			return out;
		}

		std::optional<std::filesystem::path> TryQueryRegistryPython313(HKEY a_root)
		{
			std::array<wchar_t, MAX_PATH * 2> buf{};
			DWORD bytes = static_cast<DWORD>(buf.size() * sizeof(wchar_t));
			const LSTATUS st = RegGetValueW(
				a_root,
				L"SOFTWARE\\Python\\PythonCore\\3.13\\InstallPath",
				nullptr,
				RRF_RT_REG_SZ,
				nullptr,
				buf.data(),
				&bytes);
			if (st != ERROR_SUCCESS || bytes < sizeof(wchar_t)) {
				return std::nullopt;
			}
			std::filesystem::path dir(buf.data());
			if (HasPythonDll(dir)) {
				return dir;
			}
			return std::nullopt;
		}
	}

	PythonInstall PythonLoader::ResolvePythonHome(const Core::RuntimeConfig& a_cfg)
	{
		std::vector<std::pair<std::filesystem::path, std::string>> candidates;

		if (!a_cfg.pythonHome.empty()) {
			const std::filesystem::path configured(Core::Paths::Utf8ToWide(a_cfg.pythonHome));
			if (configured.is_absolute()) {
				candidates.emplace_back(configured, "ini:python_home(absolute)");
			} else {
				candidates.emplace_back(Core::Paths::GetPluginDllDir() / configured, "ini:python_home(plugin-rel)");
				candidates.emplace_back(
					Core::Paths::GetPluginDllDir().parent_path() / configured,
					"ini:python_home(parent-rel)");
				candidates.emplace_back(Core::Paths::GetDataRootDir() / configured, "ini:python_home(spf-rel)");
			}
		}

		candidates.emplace_back(
			Core::Paths::GetPluginDllDir() / L"SkyrimPythonFramework" / L"python",
			"bundled(SkyrimPythonFramework/python)");
		candidates.emplace_back(Core::Paths::GetBundledPythonDir(), "bundled(Data/SKSE/Plugins/SkyrimPythonFramework/python)");
		candidates.emplace_back(Core::Paths::GetPluginDllDir() / L"python", "plugin_dir/python");

		for (const auto& [dir, label] : candidates) {
			if (HasPythonDll(dir)) {
				return BuildInstall(dir, label);
			}
		}

		// PATH lookup
		{
			std::array<wchar_t, MAX_PATH * 2> foundBuf{};
			const DWORD len = SearchPathW(nullptr, L"python313.dll", nullptr, static_cast<DWORD>(foundBuf.size()), foundBuf.data(), nullptr);
			if (len > 0 && len < foundBuf.size()) {
				std::filesystem::path dllFile(foundBuf.data());
				if (HasPythonDll(dllFile.parent_path())) {
					return BuildInstall(dllFile.parent_path(), "PATH");
				}
			}
		}

		// Windows Python Launcher registry fallback
		if (const auto regCu = TryQueryRegistryPython313(HKEY_CURRENT_USER)) {
			return BuildInstall(*regCu, "HKCU PythonCore 3.13");
		}
		if (const auto regLm = TryQueryRegistryPython313(HKEY_LOCAL_MACHINE)) {
			return BuildInstall(*regLm, "HKLM PythonCore 3.13");
		}

		PythonInstall failed;
		failed.valid = false;
		failed.errorMessage = std::format(
			"python313.dll not found. Checked INI python_home='{}', bundled '{}', PATH, and PythonCore 3.13 registry keys.",
			a_cfg.pythonHome,
			Core::Paths::PathToUtf8(Core::Paths::GetBundledPythonDir()));
		return failed;
	}

	bool PythonLoader::PreloadPythonDll(const PythonInstall& a_install, std::string& a_outError)
	{
		if (!a_install.valid || a_install.dllPath.empty()) {
			a_outError = a_install.errorMessage.empty() ? "Invalid PythonInstall" : a_install.errorMessage;
			return false;
		}

		HMODULE mod = LoadLibraryExW(
			a_install.dllPath.c_str(),
			nullptr,
			LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);

		if (!mod) {
			mod = LoadLibraryW(a_install.dllPath.c_str());
		}

		if (!mod) {
			const DWORD err = GetLastError();
			a_outError = std::format(
				"Failed to preload '{}' (Win32 error {})",
				Core::Paths::PathToUtf8(a_install.dllPath),
				err);
			return false;
		}

		return true;
	}
}
