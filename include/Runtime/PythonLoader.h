#pragma once

#include "Core/Config.h"

namespace SPF::Runtime
{
	struct PythonInstall
	{
		bool                  valid{ false };
		std::filesystem::path homeDir;
		std::filesystem::path dllPath;
		std::filesystem::path zipPath;
		std::filesystem::path libDir;
		std::filesystem::path dynLoadDir;
		std::filesystem::path sitePackagesDir;
		std::string           sourceLabel;
		std::string           errorMessage;
	};

	class PythonLoader
	{
	public:
		static PythonInstall ResolvePythonHome(const Core::RuntimeConfig& a_cfg);
		static bool          PreloadPythonDll(const PythonInstall& a_install, std::string& a_outError);
	};
}
