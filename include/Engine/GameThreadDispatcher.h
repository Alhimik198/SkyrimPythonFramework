#pragma once

#include "Core/Config.h"
#include "Core/Diagnostics.h"
#include "Core/SessionManager.h"

namespace SPF::Engine
{
	class GameThreadDispatcher
	{
	public:
		static GameThreadDispatcher* GetSingleton();

		void RecordGameThreadId() noexcept;
		bool IsOnGameThread() const noexcept;

		// Per-frame liveness mark from game-thread hooks. While no mark arrives for
		// kStallThresholdMs (alt-tab / minimized: Skyrim stops pumping frames and SKSE tasks),
		// sync queries fail fast instead of waiting out their timeout.
		static constexpr std::int64_t kStallThresholdMs = 500;
		void Heartbeat() noexcept;
		// The mark of a hook that runs every frame. Without such a hook a pause between two tasks
		// says nothing, and the game never counts as stalled.
		void FrameBeat() noexcept;
		bool IsGameThreadStalled() const noexcept;

		bool PostMutation(std::string a_tag, std::function<void()> a_fn, bool a_sessionBound = true);

		/// Where the movies of menus (GFx) may be touched. The game advances the HUD on a worker thread while
		/// the game thread goes on, so an ordinary task may write into a movie that is being read: its lists
		/// break, and the game crashes or hangs later, in anybody's code. SKSE runs these tasks on that
		/// same worker, before it advances the movies: so no question to the game thread from inside of one.
		bool PostUi(std::string a_tag, std::function<void()> a_fn, bool a_sessionBound = true);

		template <typename T>
		std::optional<T> RunUiQuery(std::string a_tag, std::function<T()> a_fn)
		{
			return RunSyncQuery<T>(std::move(a_tag), std::move(a_fn), std::chrono::milliseconds{ 0 }, true);
		}

		template <typename T>
		std::optional<T> RunSyncQuery(
			std::string               a_tag,
			std::function<T()>        a_fn,
			std::chrono::milliseconds a_timeout = std::chrono::milliseconds{ 0 },
			bool                      a_ui = false)
		{
			if (IsOnGameThread()) {
				return a_fn();
			}

			if (IsGameThreadStalled()) {
				NoteStall(a_tag);
				return std::nullopt;
			}

			Core::Diagnostics::GetSingleton()->AddSyncQuery();
			const auto cfg = Core::ConfigManager::GetSingleton()->Get();
			if (a_timeout.count() <= 0) {
				a_timeout = std::chrono::milliseconds(cfg.syncQueryTimeoutMs);
			}

			auto promise = std::make_shared<std::promise<std::optional<T>>>();
			auto future = promise->get_future();

			// Nobody waits for the answer any more: the task must not run later, or a spawn
			// leaves a reference no script knows about.
			struct Abandon
			{
				std::shared_ptr<std::atomic<bool>> flag{ std::make_shared<std::atomic<bool>>(false) };
				~Abandon() { *flag = true; }
			} abandon;

			const std::string tagCopy = a_tag;
			// The task alone holds the promise: when it is thrown away, the wait ends at once.
			std::function<void()> task = [promise = std::move(promise), gone = abandon.flag, fn = std::move(a_fn)]() mutable {
				if (*gone) return;
				try {
					promise->set_value(fn());
				} catch (...) {
					try {
						promise->set_value(std::nullopt);
					} catch (...) {
					}
				}
			};
			const bool queued = a_ui ? PostUi(std::move(a_tag), std::move(task)) :
			                           EnqueueTask(Core::SessionManager::GetSingleton()->Generation(), true, std::move(a_tag), std::move(task), true);

			if (!queued) {
				return std::nullopt;
			}

			// Wait in slices: if the game thread stalls (loading screen) or the session changes
			// mid-wait, give up quietly instead of burning the whole timeout and warning.
			const auto startGen = Core::SessionManager::GetSingleton()->Generation();
			const auto deadline = std::chrono::steady_clock::now() + a_timeout;
			bool       ready = false;
			while (!(ready = future.wait_for(std::chrono::milliseconds{ 25 }) == std::future_status::ready)) {
				if (IsGameThreadStalled()) {
					NoteStall(tagCopy);
					return std::nullopt;
				}
				if (Core::SessionManager::GetSingleton()->Generation() != startGen) return std::nullopt;
				if (std::chrono::steady_clock::now() >= deadline) break;
			}
			if (!ready) {
				Core::Diagnostics::GetSingleton()->AddSyncQueryTimeout();
				const auto msg = std::format("Sync query '{}' timed out ({} ms).", tagCopy, a_timeout.count());
				Core::Diagnostics::GetSingleton()->Record("warn", "Dispatcher", msg);
				logger::warn("[Dispatcher] {}", msg);
				return std::nullopt;
			}

			// The task may be discarded without running (session change / ClearSessionTasks),
			// which destroys the promise and makes get() throw std::future_error (broken_promise).
			try {
				return future.get();
			} catch (const std::future_error&) {
				return std::nullopt;
			}
		}

		void DrainOnGameThread();
		/// The game thread stands still until a_done(), but goes on answering scripts. At the end the
		/// queue is empty, whatever the budget of a frame. Loads and saves asked for meanwhile wait.
		/// Autosaves and quicksaves are written by a thread of their own while the game thread stands:
		/// then that thread answers questions in its place, see SavingRules.h. False: a_limit ran out.
		bool HoldUntil(const std::function<bool()>& a_done, std::chrono::milliseconds a_limit);
		void WakeHolder();  // a_done() may have changed
		void ClearSessionTasks();
		std::size_t QueueDepth() const;

	private:
		GameThreadDispatcher() = default;

		struct QueuedTask
		{
			std::uint64_t         sessionGen{ 0 };
			bool                  sessionBound{ true };
			std::string           tag;
			std::function<void()> fn;
			bool                  question{ false };  // somebody waits for the answer
		};

		bool EnqueueTask(std::uint64_t a_gen, bool a_sessionBound, std::string a_tag, std::function<void()> a_fn, bool a_question = false);
		void ScheduleDrainIfNeeded();
		static void RunTask(QueuedTask& a_task);
		void NoteStall(const std::string& a_tag) noexcept;
		static std::int64_t NowMs() noexcept;

		mutable std::mutex     mutex_;
		std::condition_variable wake_;  // for HoldUntil
		std::deque<QueuedTask> queue_;
		std::atomic<bool>      drainScheduled_{ false };
		std::atomic<int>       draining_{ 0 };
		std::atomic<DWORD>     gameThreadId_{ 0 };
		std::atomic<std::int64_t> lastBeatMs_{ 0 };
		std::atomic<bool>         framesBeat_{ false };
		std::atomic<std::int64_t> stallSinceMs_{ 0 };
		std::atomic<std::uint64_t> stallSkipped_{ 0 };
	};
}
