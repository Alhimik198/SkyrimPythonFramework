#include "Runtime/PythonRuntime.h"

#include "Core/Config.h"
#include "Core/Diagnostics.h"
#include "Core/Paths.h"
#include "Engine/EventBridge.h"
#include "Runtime/FileWatcher.h"
#include "Runtime/NativeBindings.h"
#include "Runtime/PythonLoader.h"
#include "Runtime/ScriptWatchdog.h"

#pragma warning(push)
#pragma warning(disable : 4127 4456 4457 4458 4459 4996)
#include <pybind11/embed.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#pragma warning(pop)

namespace py = pybind11;

namespace SPF::Runtime
{
	namespace
	{
		constexpr const char* kStdRedirectScript = R"(
import sys
import _spf_native

class _SpfLogStream:
    def __init__(self, log_fn):
        self._log_fn = log_fn
        self._buf = ""

    def write(self, data):
        if not data:
            return 0
        self._buf += str(data)
        while "\n" in self._buf:
            line, self._buf = self._buf.split("\n", 1)
            line = line.rstrip("\r")
            if line:
                self._log_fn(line)
        return len(data)

    def flush(self):
        if self._buf:
            line = self._buf.rstrip("\r\n")
            self._buf = ""
            if line:
                self._log_fn(line)

    def isatty(self):
        return False

sys.stdout = _SpfLogStream(_spf_native.log_info)
sys.stderr = _SpfLogStream(_spf_native.log_error)
)";

		bool InitializeInterpreter(const PythonInstall& a_install, const Core::RuntimeConfig& a_cfg)
		{
			if (!RegisterNativeEmbeddedModule()) {
				logger::error("Failed to append _spf_native to CPython inittab");
				Core::Diagnostics::GetSingleton()->Record("error", "PythonRuntime", "Failed to register _spf_native inittab");
				return false;
			}

			PyConfig config;
			PyConfig_InitPythonConfig(&config);

			config.isolated = 1;
			config.install_signal_handlers = 0;
			config.use_environment = 0;
			config.parse_argv = 0;
			config.write_bytecode = a_cfg.writeBytecode ? 1 : 0;
			config.module_search_paths_set = 1;

			auto setWideStr = [](PyConfig& a_c, wchar_t** a_field, const std::filesystem::path& a_val) -> bool {
				const PyStatus st = PyConfig_SetString(&a_c, a_field, a_val.c_str());
				return !PyStatus_Exception(st);
			};

			auto appendPath = [](PyConfig& a_c, const std::filesystem::path& a_p) {
				if (a_p.empty()) {
					return;
				}
				std::error_code ec;
				if (std::filesystem::exists(a_p, ec)) {
					PyWideStringList_Append(&a_c.module_search_paths, a_p.c_str());
				}
			};

			if (!setWideStr(config, &config.home, a_install.homeDir) ||
				!setWideStr(config, &config.program_name, a_install.homeDir / L"python.exe")) {
				PyConfig_Clear(&config);
				logger::error("PyConfig_SetString failed for Python home '{}'", Core::Paths::PathToUtf8(a_install.homeDir));
				return false;
			}

			// Search order: SPF bundled SDK -> user scripts -> stdlib zip/Lib -> DLLs -> site-packages
			std::error_code ec;
			std::filesystem::create_directories(Core::Paths::GetLibDir(), ec);
			std::filesystem::create_directories(Core::Paths::GetScriptsDir(), ec);

			appendPath(config, Core::Paths::GetLibDir());
			appendPath(config, Core::Paths::GetScriptsDir());
			appendPath(config, a_install.zipPath);
			appendPath(config, a_install.libDir);
			appendPath(config, a_install.dynLoadDir);
			appendPath(config, a_install.sitePackagesDir);
			appendPath(config, a_install.homeDir);

			const PyStatus status = Py_InitializeFromConfig(&config);
			PyConfig_Clear(&config);

			if (PyStatus_Exception(status)) {
				logger::error(
					"Py_InitializeFromConfig failed: {}",
					status.err_msg ? status.err_msg : "unknown error");
				Core::Diagnostics::GetSingleton()->Record(
					"error",
					"PythonRuntime",
					status.err_msg ? status.err_msg : "Py_InitializeFromConfig failed");
				return false;
			}

			return true;
		}
	}

	PythonRuntime* PythonRuntime::GetSingleton()
	{
		static PythonRuntime instance;
		return &instance;
	}

	PythonRuntime::~PythonRuntime()
	{
		// Avoid blocking or calling Py_FinalizeEx if tearing down inside DLL_PROCESS_DETACH.
		stopRequested_.store(true, std::memory_order_release);
		Engine::EventBridge::GetSingleton()->RequestStop();
	}

	void PythonRuntime::Start()
	{
		bool expected = false;
		if (!started_.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
			return;
		}

		stopRequested_.store(false, std::memory_order_release);
		worker_ = std::jthread([this]() { WorkerMain(); });
	}

	void PythonRuntime::RequestStop()
	{
		stopRequested_.store(true, std::memory_order_release);
		FileWatcher::GetSingleton()->Stop();
		Engine::EventBridge::GetSingleton()->RequestStop();
		if (worker_.joinable()) {
			worker_.join();
		}
	}

	void PythonRuntime::RequestReloadAll()
	{
		reloadRequested_.store(true, std::memory_order_release);
		Engine::EventBridge::GetSingleton()->NotifyWake();
	}

	bool PythonRuntime::IsStarted() const noexcept
	{
		return started_.load(std::memory_order_acquire);
	}

	bool PythonRuntime::IsReady() const noexcept
	{
		return ready_.load(std::memory_order_acquire);
	}

	void PythonRuntime::WorkerMain()
	{
		const auto cfg = Core::ConfigManager::GetSingleton()->Get();
		if (!cfg.enabled) {
			logger::info("SkyrimPythonFramework disabled in INI (enabled = false)");
			Core::Diagnostics::GetSingleton()->Record("info", "PythonRuntime", "Framework disabled via INI");
			return;
		}

		const auto install = PythonLoader::ResolvePythonHome(cfg);
		if (!install.valid) {
			logger::error("{}", install.errorMessage);
			Core::Diagnostics::GetSingleton()->Record("error", "PythonLoader", install.errorMessage);
			return;
		}

		std::string preloadError;
		if (!PythonLoader::PreloadPythonDll(install, preloadError)) {
			logger::error("{}", preloadError);
			Core::Diagnostics::GetSingleton()->Record("error", "PythonLoader", preloadError);
			return;
		}

		logger::info(
			"Preloaded CPython 3.13 from '{}' (source: {})",
			Core::Paths::PathToUtf8(install.homeDir),
			install.sourceLabel);

		if (!InitializeInterpreter(install, cfg)) {
			return;
		}

		if (cfg.hotReload) {
			FileWatcher::GetSingleton()->Start(Core::Paths::GetScriptsDir(), cfg.debounceMs);
		}

		try {
			py::exec(kStdRedirectScript);

			py::module_ runtimeLoop = py::module_::import("spf.runtime_loop");
			py::object  pyMonotonic = py::module_::import("time").attr("monotonic");
			const std::string scriptsDirUtf8 = Core::Paths::PathToUtf8(Core::Paths::GetScriptsDir());
			runtimeLoop.attr("bootstrap")(scriptsDirUtf8);

			ready_.store(true, std::memory_order_release);
			logger::info("PythonRuntime ready; scripts directory: '{}'", scriptsDirUtf8);
			Core::Diagnostics::GetSingleton()->Record("info", "PythonRuntime", "Python interpreter bootstrapped");

			const std::size_t batchSize = std::clamp<std::size_t>(cfg.eventBatchSize, 1, 512);
			constexpr auto kWaitSlice = std::chrono::milliseconds(50);

			while (!stopRequested_.load(std::memory_order_acquire)) {
				std::vector<Engine::EventSnapshot> events;
				std::vector<std::string> changedFiles;
				{
					py::gil_scoped_release release;
					events = Engine::EventBridge::GetSingleton()->PopBatch(batchSize, kWaitSlice);
					changedFiles = FileWatcher::GetSingleton()->PopChangedFiles();
				}

				if (stopRequested_.load(std::memory_order_acquire)) {
					break;
				}

				const bool forceReload = reloadRequested_.exchange(false, std::memory_order_acq_rel);

				nlohmann::json eventsArray = nlohmann::json::array();
				for (const auto& ev : events) {
					eventsArray.push_back({
						{ "name", ev.name },
						{ "source", ev.source },
						{ "timestamp_ms", ev.timestampMs },
						{ "session_gen", ev.sessionGen },
						{ "payload", ev.payload }
					});
				}

				const double nowSec = pyMonotonic().cast<double>();
				const bool   gamePaused = Engine::EventBridge::GetSingleton()->IsGamePaused();

				try {
					runtimeLoop.attr("tick")(eventsArray.dump(), changedFiles, nowSec, forceReload, gamePaused);
				} catch (const py::error_already_set& pyErr) {
					logger::error("Python tick exception: {}", pyErr.what());
					auto* diag = Core::Diagnostics::GetSingleton();
					diag->AddPythonError();
					diag->Record("error", "PythonRuntime", pyErr.what());
				}
			}

			try {
				runtimeLoop.attr("shutdown")();
			} catch (const py::error_already_set& pyErr) {
				logger::warn("Python shutdown exception: {}", pyErr.what());
			}
		} catch (const py::error_already_set& pyErr) {
			logger::error("Fatal Python bootstrap error: {}", pyErr.what());
			auto* diag = Core::Diagnostics::GetSingleton();
			diag->AddPythonError();
			diag->Record("error", "PythonRuntime", pyErr.what());
		} catch (const std::exception& ex) {
			logger::error("Unexpected C++ exception in PythonRuntime: {}", ex.what());
			Core::Diagnostics::GetSingleton()->Record("error", "PythonRuntime", ex.what());
		}

		ready_.store(false, std::memory_order_release);
		if (Py_IsInitialized() != 0) {
			// Release the GIL while joining: the watchdog thread may be waiting in PyGILState_Ensure.
			PyThreadState* ts = PyEval_SaveThread();
			ScriptWatchdog::GetSingleton()->Stop();
			PyEval_RestoreThread(ts);
		}
		FileWatcher::GetSingleton()->Stop();

		if (Py_IsInitialized() != 0) {
			Py_FinalizeEx();
		}
	}
}
