#pragma once

namespace SPF::Core
{
	struct DiagnosticEntry
	{
		std::uint64_t timestampMs{ 0 };
		std::string   level;
		std::string   category;
		std::string   message;
	};

	struct PerfSnapshot
	{
		std::uint64_t eventsReceived{ 0 };
		std::uint64_t eventsDropped{ 0 };
		std::uint64_t tasksQueued{ 0 };
		std::uint64_t tasksExecuted{ 0 };
		std::uint64_t tasksDropped{ 0 };
		std::uint64_t syncQueries{ 0 };
		std::uint64_t syncQueryTimeouts{ 0 };
		std::uint64_t lastGameThreadDrainUs{ 0 };
		std::uint64_t maxGameThreadDrainUs{ 0 };
		std::uint64_t reloadCount{ 0 };
		std::uint64_t pythonErrors{ 0 };
	};

	class Diagnostics
	{
	public:
		static constexpr std::size_t kMaxEntries = 512;

		static Diagnostics* GetSingleton();

		void Record(std::string_view a_level, std::string_view a_category, std::string_view a_message);
		std::vector<DiagnosticEntry> Recent(std::size_t a_limit = 64) const;

		void AddEventsReceived(std::uint64_t a_n = 1) noexcept;
		void AddEventsDropped(std::uint64_t a_n = 1) noexcept;
		void AddTaskQueued() noexcept;
		void AddTaskExecuted() noexcept;
		void AddTaskDropped() noexcept;
		void AddSyncQuery() noexcept;
		void AddSyncQueryTimeout() noexcept;
		void RecordGameThreadDrainUs(std::uint64_t a_us) noexcept;
		void AddReload() noexcept;
		void AddPythonError() noexcept;

		PerfSnapshot GetPerfSnapshot() const noexcept;

	private:
		Diagnostics() = default;

		mutable std::mutex          mutex_;
		std::deque<DiagnosticEntry> entries_;

		std::atomic<std::uint64_t> eventsReceived_{ 0 };
		std::atomic<std::uint64_t> eventsDropped_{ 0 };
		std::atomic<std::uint64_t> tasksQueued_{ 0 };
		std::atomic<std::uint64_t> tasksExecuted_{ 0 };
		std::atomic<std::uint64_t> tasksDropped_{ 0 };
		std::atomic<std::uint64_t> syncQueries_{ 0 };
		std::atomic<std::uint64_t> syncQueryTimeouts_{ 0 };
		std::atomic<std::uint64_t> lastGameThreadDrainUs_{ 0 };
		std::atomic<std::uint64_t> maxGameThreadDrainUs_{ 0 };
		std::atomic<std::uint64_t> reloadCount_{ 0 };
		std::atomic<std::uint64_t> pythonErrors_{ 0 };
	};
}
