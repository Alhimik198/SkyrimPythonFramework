#include "Core/Diagnostics.h"

namespace SPF::Core
{
	namespace
	{
		std::uint64_t NowEpochMs()
		{
			const auto now = std::chrono::system_clock::now().time_since_epoch();
			return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
		}
	}

	Diagnostics* Diagnostics::GetSingleton()
	{
		static Diagnostics singleton;
		return &singleton;
	}

	void Diagnostics::Record(std::string_view a_level, std::string_view a_category, std::string_view a_message)
	{
		DiagnosticEntry entry{
			NowEpochMs(),
			std::string(a_level),
			std::string(a_category),
			std::string(a_message)
		};

		std::scoped_lock lk(mutex_);
		if (entries_.size() >= kMaxEntries) {
			entries_.pop_front();
		}
		entries_.push_back(std::move(entry));
	}

	std::vector<DiagnosticEntry> Diagnostics::Recent(std::size_t a_limit) const
	{
		std::scoped_lock lk(mutex_);
		const std::size_t count = std::min(a_limit, entries_.size());
		std::vector<DiagnosticEntry> out;
		out.reserve(count);
		for (auto it = entries_.end() - static_cast<std::ptrdiff_t>(count); it != entries_.end(); ++it) {
			out.push_back(*it);
		}
		return out;
	}

	void Diagnostics::AddEventsReceived(std::uint64_t a_n) noexcept
	{
		eventsReceived_.fetch_add(a_n, std::memory_order_relaxed);
	}

	void Diagnostics::AddEventsDropped(std::uint64_t a_n) noexcept
	{
		eventsDropped_.fetch_add(a_n, std::memory_order_relaxed);
	}

	void Diagnostics::AddTaskQueued() noexcept
	{
		tasksQueued_.fetch_add(1, std::memory_order_relaxed);
	}

	void Diagnostics::AddTaskExecuted() noexcept
	{
		tasksExecuted_.fetch_add(1, std::memory_order_relaxed);
	}

	void Diagnostics::AddTaskDropped() noexcept
	{
		tasksDropped_.fetch_add(1, std::memory_order_relaxed);
	}

	void Diagnostics::AddSyncQuery() noexcept
	{
		syncQueries_.fetch_add(1, std::memory_order_relaxed);
	}

	void Diagnostics::AddSyncQueryTimeout() noexcept
	{
		syncQueryTimeouts_.fetch_add(1, std::memory_order_relaxed);
	}

	void Diagnostics::RecordGameThreadDrainUs(std::uint64_t a_us) noexcept
	{
		lastGameThreadDrainUs_.store(a_us, std::memory_order_relaxed);
		auto prev = maxGameThreadDrainUs_.load(std::memory_order_relaxed);
		while (a_us > prev && !maxGameThreadDrainUs_.compare_exchange_weak(prev, a_us, std::memory_order_relaxed)) {
		}
	}

	void Diagnostics::AddReload() noexcept
	{
		reloadCount_.fetch_add(1, std::memory_order_relaxed);
	}

	void Diagnostics::AddPythonError() noexcept
	{
		pythonErrors_.fetch_add(1, std::memory_order_relaxed);
	}

	PerfSnapshot Diagnostics::GetPerfSnapshot() const noexcept
	{
		return PerfSnapshot{
			eventsReceived_.load(std::memory_order_relaxed),
			eventsDropped_.load(std::memory_order_relaxed),
			tasksQueued_.load(std::memory_order_relaxed),
			tasksExecuted_.load(std::memory_order_relaxed),
			tasksDropped_.load(std::memory_order_relaxed),
			syncQueries_.load(std::memory_order_relaxed),
			syncQueryTimeouts_.load(std::memory_order_relaxed),
			lastGameThreadDrainUs_.load(std::memory_order_relaxed),
			maxGameThreadDrainUs_.load(std::memory_order_relaxed),
			reloadCount_.load(std::memory_order_relaxed),
			pythonErrors_.load(std::memory_order_relaxed)
		};
	}
}
