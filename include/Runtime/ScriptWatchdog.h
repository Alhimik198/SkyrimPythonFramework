#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>

namespace SPF::Runtime
{
	// Interrupts runaway Python user code (infinite loops, very slow handlers) on the SPF
	// worker thread by raising spf.guard.ScriptTimeout (a BaseException) inside it via
	// PyThreadState_SetAsyncExc. Only code between Enter()/Exit() (user callbacks wrapped by
	// spf.guard) can be interrupted, so framework bookkeeping is never torn mid-way.
	// Limitation: code blocked inside a C call that holds the GIL cannot be interrupted until
	// it returns to the interpreter.
	class ScriptWatchdog
	{
	public:
		static ScriptWatchdog* GetSingleton();

		// Called on the Python worker thread with the GIL held.
		void Configure(void* a_excType, std::uint32_t a_timeoutMs);
		void Enter();
		void Exit();
		// Pause the clock while the worker waits on the game thread without the GIL (sync
		// queries); frame hitches must not count as script time. Worker thread only.
		bool Suspend();  // false (no-op) when not called on the worker thread
		void Resume();

		void Start();
		void Stop();

		std::uint32_t TimeoutMs() const noexcept { return timeoutMs_.load(std::memory_order_relaxed); }
		std::uint64_t FiredCount() const noexcept { return fired_.load(std::memory_order_relaxed); }

	private:
		ScriptWatchdog() = default;
		~ScriptWatchdog()
		{
			// Static destruction may run under the loader lock: never join here.
			if (thread_.joinable()) {
				thread_.request_stop();
				thread_.detach();
			}
		}
		void Loop(std::stop_token a_st);

		std::atomic<void*>         excType_{ nullptr };
		std::atomic<std::uint32_t> timeoutMs_{ 0 };
		std::atomic<unsigned long> workerIdent_{ 0 };
		std::atomic<int>           depth_{ 0 };
		std::atomic<std::uint64_t> entrySeq_{ 0 };
		std::atomic<std::uint64_t> entryStartMs_{ 0 };
		std::atomic<std::uint64_t> firedSeq_{ 0 };
		std::atomic<std::uint64_t> lastFireMs_{ 0 };
		int                        suspendDepth_{ 0 };     // worker thread only
		std::uint64_t              suspendedStart_{ 0 };   // worker thread only
		std::uint64_t              suspendBeganMs_{ 0 };   // worker thread only
		std::atomic<std::uint64_t> fired_{ 0 };
		std::jthread               thread_;
	};
}
