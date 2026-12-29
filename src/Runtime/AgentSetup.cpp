#include "Runtime/AgentSetup.h"

#include "Core/Paths.h"

#include <ShlObj.h>
#include <shellapi.h>

namespace SPF::Runtime
{
	namespace
	{
		namespace fs = std::filesystem;
		using Core::Paths;

		std::string ReadText(const fs::path& a_file)
		{
			std::ifstream in(a_file, std::ios::binary);
			return { std::istreambuf_iterator<char>(in), {} };
		}

		bool SameFile(const fs::path& a_from, const fs::path& a_to)
		{
			std::error_code ec, ec2;
			const auto      size = fs::file_size(a_from, ec);
			return !ec && size == fs::file_size(a_to, ec2) && !ec2 && ReadText(a_from) == ReadText(a_to);
		}

		/// Files of a running server are locked: those stay old until the next start of the game.
		void CopyTree(const fs::path& a_from, const fs::path& a_to, std::string& a_error)
		{
			std::error_code ec;
			fs::create_directories(a_to, ec);
			for (const auto& entry : fs::recursive_directory_iterator(a_from, ec)) {
				if (!entry.is_regular_file(ec)) continue;
				const auto to = a_to / fs::relative(entry.path(), a_from, ec);
				if (SameFile(entry.path(), to)) continue;
				fs::create_directories(to.parent_path(), ec);
				std::error_code failed;
				fs::copy_file(entry.path(), to, fs::copy_options::overwrite_existing, failed);
				if (failed) a_error = std::format("{}: {}", Paths::PathToUtf8(to), Paths::WideToUtf8(Paths::Utf8ToWide(failed.message())));
			}
		}

		/// Runs our own server with other arguments and returns what it printed.
		std::string RunServer(const std::wstring& a_args)
		{
			const auto   folder = AgentSetup::Folder();
			std::wstring line = L"\"" + (folder / L"python" / L"python.exe").wstring() + L"\" \"" + (folder / L"server.py").wstring() + L"\" " + a_args;

			SECURITY_ATTRIBUTES inherit{ sizeof(inherit), nullptr, TRUE };
			HANDLE              read = nullptr, write = nullptr;
			if (!::CreatePipe(&read, &write, &inherit, 0)) return {};
			::SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);
			STARTUPINFOW start{ sizeof(start) };
			start.dwFlags = STARTF_USESTDHANDLES;
			start.hStdOutput = write;
			start.hStdError = write;
			PROCESS_INFORMATION process{};
			const bool ok = ::CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, folder.c_str(), &start, &process);
			::CloseHandle(write);
			std::string out;
			if (ok) {
				char  part[4096];
				DWORD got = 0;
				while (::ReadFile(read, part, sizeof(part), &got, nullptr) && got > 0) out.append(part, got);
				::WaitForSingleObject(process.hProcess, 5000);
				::CloseHandle(process.hThread);
				::CloseHandle(process.hProcess);
			}
			::CloseHandle(read);
			while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
			return out;
		}

		fs::path Extension() { return AgentSetup::Folder() / L"skyrim-spf.mcpb"; }
	}

	AgentSetup* AgentSetup::GetSingleton()
	{
		static AgentSetup singleton;
		return &singleton;
	}

	fs::path AgentSetup::Folder()
	{
		static const fs::path folder = [] {
			PWSTR    raw = nullptr;
			fs::path out;
			if (SUCCEEDED(::SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &raw))) out = raw;
			::CoTaskMemFree(raw);
			return out / L"TheElderPythonScrolls" / L"ai";
		}();
		return folder;
	}

	fs::path AgentSetup::LinkFolder()
	{
		// Not in AppData: programs from the Microsoft Store get a private copy of it.
		const auto logs = SKSE::log::log_directory();
		return logs ? *logs / L"spf_ai" : fs::path{};
	}

	std::string AgentSetup::Command()
	{
		const auto folder = Folder();
		return std::format("claude mcp add --scope user --transport stdio skyrim -- \"{}\" \"{}\"",
			Paths::PathToUtf8(folder / L"python" / L"python.exe"), Paths::PathToUtf8(folder / L"server.py"));
	}

	std::string AgentSetup::Settings()
	{
		const auto folder = Folder();
		return nlohmann::ordered_json{ { "mcpServers", { { "skyrim", {
			{ "type", "stdio" },
			{ "command", Paths::PathToUtf8(folder / L"python" / L"python.exe") },
			{ "args", { Paths::PathToUtf8(folder / L"server.py") } } } } } } }.dump(2);
	}

	void AgentSetup::Work(std::function<void()> a_job)
	{
		{
			std::scoped_lock lk(mutex_);
			if (state_.busy) return;
			state_.busy = true;
		}
		std::thread([this, job = std::move(a_job)] {
			try {
				job();
			} catch (const std::exception& e) {
				logger::error("[Agent] {}", e.what());
				std::scoped_lock lk(mutex_);
				state_.answer = Paths::WideToUtf8(Paths::Utf8ToWide(e.what()));
			}
			std::scoped_lock lk(mutex_);
			state_.busy = false;
		}).detach();
	}

	void AgentSetup::Start()
	{
		Work([this] {
			const auto  from = Paths::GetDataRootDir() / L"ai";
			const auto  python = Paths::GetBundledPythonDir();
			const auto  to = Folder();
			std::string error;
			std::error_code ec;
			if (!fs::is_regular_file(from / L"server.py", ec)) {
				error = "the mod has no ai folder";
			} else {
				CopyTree(from, to, error);
				for (const auto* name : { L"python313.dll", L"python3.dll", L"vcruntime140.dll", L"vcruntime140_1.dll", L"LICENSE.txt" }) {
					if (!SameFile(python / name, to / L"python" / name)) {
						std::error_code failed;
						fs::copy_file(python / name, to / L"python" / name, fs::copy_options::overwrite_existing, failed);
					}
				}
				CopyTree(python / L"Lib", to / L"python" / L"Lib", error);
				if (const auto skills = Paths::GetDataRootDir() / L"skills"; fs::is_directory(skills, ec)) {
					// Anew each time: a file that the mod no longer has must not be installed.
					const auto there = to.parent_path() / L"skills";
					fs::remove_all(there, ec);
					CopyTree(skills, there, error);
				}
				if (const auto made = RunServer(L"--make-extension"); !made.starts_with("ok")) error = made.empty() ? "the server does not start" : made;
			}
			if (error.empty()) logger::info("[Agent] Files for AI programs are ready: {}", Paths::PathToUtf8(to));
			else logger::warn("[Agent] Files for AI programs: {}", error);
			{
				std::scoped_lock lk(mutex_);
				state_.ready = fs::is_regular_file(to / L"python" / L"python313.dll", ec) && fs::is_regular_file(to / L"server.py", ec);
				state_.error = error;
			}
			RefreshApps();
		});
	}

	void AgentSetup::RefreshApps()
	{
		std::vector<App> apps;
		const auto       list = nlohmann::json::parse(RunServer(L"--apps"), nullptr, false);
		if (list.is_array()) {
			for (const auto& a : list) {
				apps.push_back({ a.value("id", ""), a.value("title", ""), a.value("found", false), a.value("connected", false), a.value("skills", "") });
			}
		}
		std::scoped_lock lk(mutex_);
		if (!apps.empty()) state_.apps = std::move(apps);
	}

	AgentSetup::State AgentSetup::GetState() const
	{
		std::scoped_lock lk(mutex_);
		return state_;
	}

	void AgentSetup::Connect(std::string a_app, bool a_connect)
	{
		Work([this, app = std::move(a_app), a_connect] {
			auto answer = RunServer((a_connect ? L"--connect " : L"--disconnect ") + Paths::Utf8ToWide(app));
			logger::info("[Agent] {} {}: {}", a_connect ? "connect" : "disconnect", app, answer);
			{
				std::scoped_lock lk(mutex_);
				state_.answer = std::move(answer);
			}
			RefreshApps();
		});
	}

	void AgentSetup::Refresh()
	{
		{
			std::scoped_lock lk(mutex_);
			if (state_.busy || !state_.ready || ::GetTickCount64() - refreshed_ < 10000) return;
			refreshed_ = ::GetTickCount64();
		}
		std::thread([this] { RefreshApps(); }).detach();
	}

	void AgentSetup::Check()
	{
		Work([this] {
			auto             answer = RunServer(L"--check");
			std::scoped_lock lk(mutex_);
			state_.answer = answer.empty() ? "The server does not start." : std::move(answer);
		});
	}

	void AgentSetup::InstallSkills()
	{
		Work([this] {
			auto answer = RunServer(L"--install-skills");
			logger::info("[Agent] skills: {}", answer);
			{
				std::scoped_lock lk(mutex_);
				state_.answer = std::move(answer);
			}
			RefreshApps();
		});
	}

	void AgentSetup::ShowSkillZip()
	{
		Work([] {
			RunServer(L"--zip-skill");
			ShowFile(Folder().parent_path() / L"skyrim-control.zip");
		});
	}

	void AgentSetup::ShowExtension() { ShowFile(Extension()); }

	void AgentSetup::ShowFile(const fs::path& a_file)
	{
		const auto args = L"/select,\"" + a_file.wstring() + L"\"";
		::ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
	}
}
