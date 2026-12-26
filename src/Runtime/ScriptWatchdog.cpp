#include "Runtime/ScriptWatchdog.h"

#include "Core/Diagnostics.h"

#pragma warning(push)
#pragma warning(disable : 4127 4456 4457 4458 4459 4996)
#include <Python.h>
#pragma warning(pop)

namespace SPF::Runtime
{
	namespace
	{
		std::uint64_t NowMs()
		{
			return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
				std::chrono::steady_clock::now().time_since_epoch()).count());
		}
	}

	ScriptWatchdog* ScriptWatchdog::GetSingleton()
	{
		static ScriptWatchdog singleton;
		return &singleton;
	}

	void ScriptWatchdog::Configure(void* a_excType, std::uint32_t a_timeoutMs)
	{
		Py_XINCREF(static_cast<PyObject*>(a_excType));  // GIL is held by the caller
		auto* previous = excType_.exchange(a_excType, std::memory_order_acq_rel);
		Py_XDECREF(static_cast<PyObject*>(previous));
		timeoutMs_.store(a_timeoutMs, std::memory_order_release);
		workerIdent_.store(PyThread_get_thread_ident(), std::memory_order_release);
	}

	void ScriptWatchdog::Enter()
	{
		if (depth_.fetch_add(1, std::memory_order_acq_rel) == 0) {
			entrySeq_.fetch_add(1, std::memory_order_acq_rel);
			entryStartMs_.store(NowMs(), std::memory_order_release);
		}
	}

	void ScriptWatchdog::Exit()
	{
		const auto prev = depth_.fetch_sub(1, std::memory_order_acq_rel);
		// A timeout fired for the current entry: drop any undelivered async exception so it cannot
		// surface in framework code after this region (caller holds the GIL).
		const bool fired = firedSeq_.load(std::memory_order_acquire) == entrySeq_.load(std::memory_order_acquire);
		if (fired && Py_IsInitialized() != 0) {
			PyThreadState_SetAsyncExc(workerIdent_.load(std::memory_order_acquire), nullptr);
		}
		if (prev == 1) {
			entryStartMs_.store(0, std::memory_order_release);
		} else if (fired) {
			// Nested region timed out and was handled: give the enclosing (framework) code a
			// fresh budget instead of an already-expired clock.
			entrySeq_.fetch_add(1, std::memory_order_acq_rel);
			entryStartMs_.store(NowMs(), std::memory_order_release);
		}
	}

	bool ScriptWatchdog::Suspend()
	{
		if (PyThread_get_thread_ident() != workerIdent_.load(std::memory_order_acquire)) {
			return false;
		}
		if (suspendDepth_++ == 0) {
			suspendedStart_ = entryStartMs_.exchange(0, std::memory_order_acq_rel);
			suspendBeganMs_ = NowMs();
		}
		return true;
	}

	void ScriptWatchdog::Resume()
	{
		if (suspendDepth_ > 0 && --suspendDepth_ == 0 && suspendedStart_ != 0) {
			const auto paused = NowMs() - suspendBeganMs_;
			if (depth_.load(std::memory_order_acquire) > 0) {
				entryStartMs_.store(suspendedStart_ + paused, std::memory_order_release);
			}
			suspendedStart_ = 0;
		}
	}

	void ScriptWatchdog::Start()
	{
		if (!thread_.joinable()) {
			thread_ = std::jthread([this](std::stop_token st) { Loop(st); });
		}
	}

	void ScriptWatchdog::Stop()
	{
		if (thread_.joinable()) {
			thread_.request_stop();
			thread_.join();
		}
	}

	void ScriptWatchdog::Loop(std::stop_token a_st)
	{
		while (!a_st.stop_requested()) {
			std::this_thread::sleep_for(std::chrono::milliseconds(25));

			const auto timeout = timeoutMs_.load(std::memory_order_acquire);
			const auto start = entryStartMs_.load(std::memory_order_acquire);
			auto*      exc = excType_.load(std::memory_order_acquire);
			if (timeout == 0 || start == 0 || !exc || NowMs() - start < timeout) {
				continue;
			}
			const auto seq = entrySeq_.load(std::memory_order_acquire);
			// Re-raise every `timeout` ms if the script swallows ScriptTimeout (except BaseException).
			if ((firedSeq_.load(std::memory_order_acquire) == seq &&
					NowMs() - lastFireMs_.load(std::memory_order_acquire) < timeout) ||
				Py_IsInitialized() == 0) {
				continue;
			}

			// Acquire the GIL; the worker cannot run while we hold it, so the re-check below
			// is race-free. Re-read the start time: the entry may have changed since the read above.
			const PyGILState_STATE gs = PyGILState_Ensure();
			const auto curStart = entryStartMs_.load(std::memory_order_acquire);
			exc = excType_.load(std::memory_order_acquire);  // Configure may have freed the old one
			if (exc && curStart != 0 && entrySeq_.load(std::memory_order_acquire) == seq && NowMs() - curStart >= timeout) {
				PyThreadState_SetAsyncExc(workerIdent_.load(std::memory_order_acquire), static_cast<PyObject*>(exc));
				firedSeq_.store(seq, std::memory_order_release);
				lastFireMs_.store(NowMs(), std::memory_order_release);
				fired_.fetch_add(1, std::memory_order_relaxed);
				Core::Diagnostics::GetSingleton()->Record("warn", "Watchdog",
					std::format("Python user code exceeded {} ms; ScriptTimeout raised.", timeout));
			}
			PyGILState_Release(gs);
		}
	}
}
