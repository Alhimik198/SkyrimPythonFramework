#include "Engine/GameThreadDispatcher.h"

namespace SPF::Engine
{
	GameThreadDispatcher* GameThreadDispatcher::GetSingleton()
	{
		static GameThreadDispatcher singleton;
		return &singleton;
	}

	void GameThreadDispatcher::RecordGameThreadId() noexcept
	{
		gameThreadId_.store(::GetCurrentThreadId(), std::memory_order_release);
	}

	bool GameThreadDispatcher::IsOnGameThread() const noexcept
	{
		const DWORD gt = gameThreadId_.load(std::memory_order_acquire);
		return gt != 0 && gt == ::GetCurrentThreadId();
	}

	std::int64_t GameThreadDispatcher::NowMs() noexcept
	{
		return std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::steady_clock::now().time_since_epoch())
		    .count();
	}

	void GameThreadDispatcher::Heartbeat() noexcept
	{
		const auto now = NowMs();
		lastBeatMs_.store(now, std::memory_order_release);
		if (const auto since = stallSinceMs_.exchange(0, std::memory_order_acq_rel); since != 0) {
			const auto skipped = stallSkipped_.exchange(0, std::memory_order_acq_rel);
			logger::info("[Dispatcher] Game thread resumed after {:.1f} s; {} sync query(ies) skipped while stalled.",
				static_cast<double>(now - since) / 1000.0, skipped);
		}
	}

	void GameThreadDispatcher::FrameBeat() noexcept
	{
		Heartbeat();
		framesBeat_.store(true, std::memory_order_release);
	}

	bool GameThreadDispatcher::IsGameThreadStalled() const noexcept
	{
		if (!framesBeat_.load(std::memory_order_acquire)) return false;
		const auto beat = lastBeatMs_.load(std::memory_order_acquire);
		return beat != 0 && NowMs() - beat > kStallThresholdMs;
	}

	void GameThreadDispatcher::NoteStall(const std::string& a_tag) noexcept
	{
		stallSkipped_.fetch_add(1, std::memory_order_relaxed);
		std::int64_t expected = 0;
		if (stallSinceMs_.compare_exchange_strong(expected, lastBeatMs_.load(std::memory_order_acquire),
				std::memory_order_acq_rel)) {
			try {
				logger::info("[Dispatcher] Game thread not responding (window inactive / loading?); "
							 "sync queries return no data until it resumes (first: '{}').",
					a_tag);
			} catch (...) {
			}
		}
	}

	bool GameThreadDispatcher::PostMutation(std::string a_tag, std::function<void()> a_fn, bool a_sessionBound)
	{
		// Reject game-world mutations outside an active game session (main menu / loading screen).
		if (a_sessionBound && !Core::SessionManager::GetSingleton()->IsInGame()) {
			return false;
		}
		const auto gen = a_sessionBound ? Core::SessionManager::GetSingleton()->Generation() : 0;
		return EnqueueTask(gen, a_sessionBound, std::move(a_tag), std::move(a_fn));
	}

	bool GameThreadDispatcher::EnqueueTask(std::uint64_t a_gen, bool a_sessionBound, std::string a_tag, std::function<void()> a_fn)
	{
		const auto cfg = Core::ConfigManager::GetSingleton()->Get();
		{
			std::scoped_lock lk(mutex_);
			if (queue_.size() >= cfg.maxTaskQueue) {
				Core::Diagnostics::GetSingleton()->AddTaskDropped();
				Core::Diagnostics::GetSingleton()->Record("warn", "Dispatcher",
					std::format("Task queue full ({}); dropped '{}'.", cfg.maxTaskQueue, a_tag));
				return false;
			}
			queue_.push_back(QueuedTask{ a_gen, a_sessionBound, std::move(a_tag), std::move(a_fn) });
		}
		Core::Diagnostics::GetSingleton()->AddTaskQueued();
		ScheduleDrainIfNeeded();
		return true;
	}

	void GameThreadDispatcher::ScheduleDrainIfNeeded()
	{
		if (drainScheduled_.exchange(true, std::memory_order_acq_rel)) {
			return;
		}
		auto* taskIfc = SKSE::GetTaskInterface();
		if (!taskIfc) {
			drainScheduled_.store(false, std::memory_order_release);
			return;
		}
		taskIfc->AddTask([]() {
			GameThreadDispatcher::GetSingleton()->DrainOnGameThread();
		});
	}

	void GameThreadDispatcher::DrainOnGameThread()
	{
		RecordGameThreadId();
		Heartbeat();
		drainScheduled_.store(false, std::memory_order_release);

		const auto cfg = Core::ConfigManager::GetSingleton()->Get();
		const auto budget = std::chrono::microseconds(cfg.gameThreadBudgetUs);
		const auto start = std::chrono::steady_clock::now();

		bool moreLeft = false;
		for (;;) {
			QueuedTask task;
			{
				std::scoped_lock lk(mutex_);
				if (queue_.empty()) {
					break;
				}
				task = std::move(queue_.front());
				queue_.pop_front();
				moreLeft = !queue_.empty();
			}

			const auto* session = Core::SessionManager::GetSingleton();
			const auto  currentGen = session->Generation();
			if (task.sessionBound && (!session->IsInGame() || task.sessionGen != currentGen)) {
				continue;
			}

			try {
				if (task.fn) {
					task.fn();
				}
				Core::Diagnostics::GetSingleton()->AddTaskExecuted();
			} catch (const std::exception& e) {
				Core::Diagnostics::GetSingleton()->Record("error", "Dispatcher",
					std::format("Task '{}' threw: {}", task.tag, e.what()));
				logger::error("[Dispatcher] Task '{}' exception: {}", task.tag, e.what());
			} catch (...) {
				Core::Diagnostics::GetSingleton()->Record("error", "Dispatcher",
					std::format("Task '{}' threw unknown exception.", task.tag));
				logger::error("[Dispatcher] Task '{}' unknown exception.", task.tag);
			}

			if (std::chrono::steady_clock::now() - start >= budget) {
				break;
			}
		}

		const auto elapsedUs = static_cast<std::uint64_t>(
			std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count());
		Core::Diagnostics::GetSingleton()->RecordGameThreadDrainUs(elapsedUs);

		{
			std::scoped_lock lk(mutex_);
			moreLeft = !queue_.empty();
		}
		if (moreLeft) {
			ScheduleDrainIfNeeded();
		}
	}

	void GameThreadDispatcher::ClearSessionTasks()
	{
		std::scoped_lock lk(mutex_);
		std::erase_if(queue_, [](const QueuedTask& a_t) { return a_t.sessionBound; });
	}

	std::size_t GameThreadDispatcher::QueueDepth() const
	{
		std::scoped_lock lk(mutex_);
		return queue_.size();
	}
}
