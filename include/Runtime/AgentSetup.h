#pragma once

#include <mutex>
#include <string>
#include <vector>

namespace SPF::Runtime
{
	/// Everything an AI program outside the game needs lies in one place that does not depend on the
	/// mod manager: `%LOCALAPPDATA%\TheElderPythonScrolls\ai`. Under Mod Organizer 2 the game sees
	/// the mod by a virtual path that no other program can open.
	class AgentSetup
	{
	public:
		struct App
		{
			std::string id;
			std::string title;
			bool        found{ false };
			bool        connected{ false };
			std::string skills;  // none, old, current; empty: not from a folder
		};
		struct State
		{
			bool             busy{ false };
			bool             ready{ false };   // the files are in place
			std::string      error;            // why they are not
			std::string      answer;           // of the last action, for the player
			std::vector<App> apps;
		};

		static AgentSetup* GetSingleton();

		void  Start();  // copies the files if they changed; on its own thread
		State GetState() const;

		void Connect(std::string a_app, bool a_connect);  // adds the server to a program's settings
		void Refresh();                                   // which programs are connected; now and then
		void Check();                                     // the way an AI program goes: out and back
		void InstallSkills();                             // for all programs that read them from a folder
		void ShowSkillZip();                              // the same for Claude Desktop, by hand
		void ShowExtension();                             // the .mcpb file in the file manager
		static void ShowFile(const std::filesystem::path& a_file);  // selected in the Explorer

		static std::filesystem::path Folder();
		static std::filesystem::path LinkFolder();  // requests and answers, next to the SKSE logs
		static std::string           Command();     // for Claude Code
		static std::string           Settings();    // for every program with `mcpServers`

	private:
		void Work(std::function<void()> a_job);
		void RefreshApps();

		mutable std::mutex mutex_;
		State              state_;
		std::uint64_t      refreshed_{ 0 };
	};
}
