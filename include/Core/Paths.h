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

		// Real on-disk location of an existing file. Under Mod Organizer 2 the game sees a virtual
		// Data folder (USVFS); opening the file goes through the redirection and the final path
		// names the mod folder it really lives in. Returns the input when it cannot be resolved.
		static std::filesystem::path ResolveRealFile(const std::filesystem::path& a_file);
		// Moves a file or folder to the Recycle Bin. Empty string on success, else the reason.
		static std::string MoveToRecycleBin(const std::filesystem::path& a_path);

		static std::string  PathToUtf8(const std::filesystem::path& a_path);
		static std::wstring Utf8ToWide(std::string_view a_utf8);
		static std::string  WideToUtf8(std::wstring_view a_wide);
	};
}
