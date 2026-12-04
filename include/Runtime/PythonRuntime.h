#pragma once

namespace SPF::Runtime
{
	class PythonRuntime
	{
	public:
		static PythonRuntime* GetSingleton();

		void Start();
		void RequestStop();
		void RequestReloadAll();

		bool IsStarted() const noexcept;
		bool IsReady() const noexcept;

	private:
		PythonRuntime() = default;
		~PythonRuntime();

		void WorkerMain();

		std::atomic<bool> started_{ false };
		std::atomic<bool> ready_{ false };
		std::atomic<bool> stopRequested_{ false };
		std::atomic<bool> reloadRequested_{ false };
		std::jthread      worker_;
	};
}
