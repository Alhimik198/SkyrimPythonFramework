#pragma once

#include <filesystem>
#include <string>
#include <vector>

struct ImFont;

namespace SPF::UI
{
	/// In-panel text editor for a module's files (*.py, *.json, *.txt, *.md). Saving writes
	/// `<file>.bak` with the previous contents, then the new text atomically; the script
	/// watcher hot-reloads the module as it would after an external editor. Render thread only.
	class ScriptEditor
	{
	public:
		static ScriptEditor& Get();

		void Open(const std::string& a_moduleId, const std::string& a_dirUtf8, const std::string& a_entry);
		void Draw(ImFont* a_monoFont);
		bool IsOpen() const noexcept { return open_; }
		bool IsDirty() const noexcept { return dirty_; }

	private:
		void Rescan();
		bool LoadFile(const std::filesystem::path& a_path);
		bool Save();

		bool                               open_{ false };
		bool                               dirty_{ false };
		bool                               focusText_{ false };
		std::string                        moduleId_;
		std::filesystem::path              dir_;
		std::vector<std::filesystem::path> files_;
		std::filesystem::path              current_;
		std::filesystem::path              pendingSwitch_;
		std::string                        text_;
		std::string                        status_;
		bool                               statusError_{ false };
	};
}
