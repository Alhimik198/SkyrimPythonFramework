#pragma once

namespace SPF::Core
{
	class Paths
	{
	public:
		static std::filesystem::path GetPluginDllPath();
		static std::filesystem::path GetPluginDllDir();
		static std::filesystem::path GetDataRootDir();
		static std::filesystem::path GetScriptsDir();
		static std::filesystem::path GetLibDir();
		static std::filesystem::path GetStorageDir();
		static std::filesystem::path GetBundledPythonDir();
		static std::filesystem::path GetConfigPath();

		static std::string  PathToUtf8(const std::filesystem::path& a_path);
		static std::wstring Utf8ToWide(std::string_view a_utf8);
		static std::string  WideToUtf8(std::wstring_view a_wide);
	};
}
