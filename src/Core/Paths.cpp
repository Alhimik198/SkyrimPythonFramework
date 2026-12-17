#include "Core/Config.h"
#include "Core/Paths.h"

#include <shellapi.h>

namespace SPF::Core
{
	namespace
	{
		void AnchorSymbol() {}

		std::filesystem::path GetGameDataDir()
		{
			std::wstring buf(512, L'\0');
			for (;;) {
				const DWORD len = ::GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
				if (len == 0) {
					break;
				}
				if (len < buf.size() - 1) {
					buf.resize(len);
					const auto      exeData = std::filesystem::path(buf).parent_path() / L"Data";
					std::error_code ec;
					if (std::filesystem::is_directory(exeData, ec)) {
						return exeData;
					}
					break;
				}
				buf.resize(buf.size() * 2);
			}
			return std::filesystem::path{ L"Data" };
		}
	}

	std::filesystem::path Paths::GetPluginDllPath()
	{
		HMODULE hm = nullptr;
		if (!::GetModuleHandleExW(
				GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
				reinterpret_cast<LPCWSTR>(&AnchorSymbol),
				&hm) ||
			!hm) {
			return {};
		}

		std::wstring buf(512, L'\0');
		for (;;) {
			const DWORD len = ::GetModuleFileNameW(hm, buf.data(), static_cast<DWORD>(buf.size()));
			if (len == 0) {
				return {};
			}
			if (len < buf.size() - 1) {
				buf.resize(len);
				return std::filesystem::path(buf);
			}
			buf.resize(buf.size() * 2);
		}
	}

	std::filesystem::path Paths::GetPluginDllDir()
	{
		const auto dll = GetPluginDllPath();
		return dll.empty() ? std::filesystem::path{} : dll.parent_path();
	}

	std::filesystem::path Paths::GetDataRootDir()
	{
		return GetGameDataDir() / L"SKSE" / L"Plugins" / L"SkyrimPythonFramework";
	}

	std::filesystem::path Paths::GetScriptsDir()
	{
		const auto cfg = ConfigManager::GetSingleton()->Get();
		if (!cfg.scriptsDir.empty()) {
			const auto customWide = Utf8ToWide(cfg.scriptsDir);
			if (!customWide.empty()) {
				std::filesystem::path custom(customWide);
				if (custom.is_relative()) {
					custom = GetGameDataDir() / custom;
				}
				return custom.lexically_normal();
			}
		}
		// Data/PythonScripts/<module>/ - one short folder that every MO2 mod can add modules to.
		return GetGameDataDir() / L"PythonScripts";
	}

	std::filesystem::path Paths::GetLibDir()
	{
		return GetDataRootDir() / L"lib";
	}

	std::filesystem::path Paths::GetStorageDir()
	{
		return GetDataRootDir() / L"storage";
	}

	std::filesystem::path Paths::GetBundledPythonDir()
	{
		return GetDataRootDir() / L"python";
	}

	std::filesystem::path Paths::GetConfigPath()
	{
		return GetGameDataDir() / L"SKSE" / L"Plugins" / L"SkyrimPythonFramework.ini";
	}

	std::string Paths::PathToUtf8(const std::filesystem::path& a_path)
	{
		const auto u8 = a_path.u8string();
		return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
	}

	std::wstring Paths::Utf8ToWide(std::string_view a_utf8)
	{
		if (a_utf8.empty()) return {};
		const int needed = ::MultiByteToWideChar(
			CP_UTF8, 0, a_utf8.data(), static_cast<int>(a_utf8.size()), nullptr, 0);
		if (needed <= 0) return {};
		std::wstring out(static_cast<std::size_t>(needed), L'\0');
		::MultiByteToWideChar(
			CP_UTF8, 0, a_utf8.data(), static_cast<int>(a_utf8.size()), out.data(), needed);
		return out;
	}

	std::string Paths::WideToUtf8(std::wstring_view a_wide)
	{
		if (a_wide.empty()) return {};
		const int needed = ::WideCharToMultiByte(
			CP_UTF8, 0, a_wide.data(), static_cast<int>(a_wide.size()), nullptr, 0, nullptr, nullptr);
		if (needed <= 0) return {};
		std::string out(static_cast<std::size_t>(needed), '\0');
		::WideCharToMultiByte(
			CP_UTF8, 0, a_wide.data(), static_cast<int>(a_wide.size()), out.data(), needed, nullptr, nullptr);
		return out;
	}

	std::filesystem::path Paths::ResolveRealFile(const std::filesystem::path& a_file)
	{
		const HANDLE h = ::CreateFileW(a_file.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
			nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (h == INVALID_HANDLE_VALUE) {
			return a_file;
		}
		std::wstring buf(1024, L'\0');
		DWORD        n = ::GetFinalPathNameByHandleW(h, buf.data(), static_cast<DWORD>(buf.size()), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
		if (n >= buf.size()) {
			buf.resize(n + 1);
			n = ::GetFinalPathNameByHandleW(h, buf.data(), static_cast<DWORD>(buf.size()), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
		}
		::CloseHandle(h);
		if (n == 0 || n >= buf.size()) {
			return a_file;
		}
		buf.resize(n);
		if (buf.starts_with(L"\\\\?\\UNC\\")) {
			buf = L"\\\\" + buf.substr(8);
		} else if (buf.starts_with(L"\\\\?\\")) {
			buf = buf.substr(4);
		}
		return std::filesystem::path(buf);
	}

	std::string Paths::MoveToRecycleBin(const std::filesystem::path& a_path)
	{
		std::wstring from = a_path.wstring();
		from.push_back(L'\0');  // double-NUL terminated list
		SHFILEOPSTRUCTW op{};
		op.wFunc = FO_DELETE;
		op.pFrom = from.c_str();
		op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
		const int rc = ::SHFileOperationW(&op);
		if (rc != 0) {
			return std::format("SHFileOperation error 0x{:X}", rc);
		}
		if (op.fAnyOperationsAborted) {
			return "aborted";
		}
		return {};
	}
}
