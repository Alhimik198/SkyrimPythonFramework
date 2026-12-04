#pragma once

namespace SPF::Runtime
{
	class FileWatcher
	{
	public:
		static FileWatcher* GetSingleton();

		void Start(const std::filesystem::path& a_watchDir, std::uint32_t a_debounceMs);
		void Stop();
		std::vector<std::string> PopChangedFiles();

	private:
		FileWatcher() = default;
		~FileWatcher();

		void WatchLoop();
		void PollChanges(
			const std::filesystem::path&                                                 a_dirPath,
			std::unordered_map<std::string, std::pair<std::int64_t, std::uintmax_t>>&    a_snapshot,
			bool                                                                         a_emitEvents);
		static bool IsWatchedFile(std::string_view a_relPath);

		mutable std::mutex mutex_;
		std::filesystem::path watchDir_;
		std::chrono::milliseconds debounce_{ 250 };
		std::unordered_map<std::string, std::chrono::steady_clock::time_point> pending_;

		HANDLE stopEvent_{ nullptr };
		std::atomic<bool> running_{ false };
		std::jthread worker_;
	};
}
