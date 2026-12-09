#include "Runtime/PythonRuntime.h"

#include "Core/Config.h"
#include "Core/Diagnostics.h"
#include "Core/Paths.h"
#include "Engine/EventBridge.h"
#include "Engine/GameThreadDispatcher.h"
#include "Runtime/FileWatcher.h"
#include "Runtime/NativeBindings.h"
#include "Runtime/PythonLoader.h"
#include "Papyrus/PythonCall.h"
#include "Runtime/ScriptWatchdog.h"

#pragma warning(push)
#pragma warning(disable : 4127 4456 4457 4458 4459 4996)
#include <cmath>
#include <pybind11/embed.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#pragma warning(pop)

namespace py = pybind11;

namespace
{
	// Converts an event payload straight into Python objects (no JSON text round trip).
	// Engine strings (form/cell names from localized or LE-ported mods) are not always valid UTF-8;
		// strict decoding would throw out of the worker loop. Invalid bytes become U+FFFD.
		py::str Utf8ToPyStr(const std::string& a_s)
		{
			PyObject* o = PyUnicode_DecodeUTF8(a_s.data(), static_cast<Py_ssize_t>(a_s.size()), "replace");
			if (!o) {
				PyErr_Clear();
				return py::str("");
			}
			return py::reinterpret_steal<py::str>(o);
		}

		py::object JsonToPy(const nlohmann::json& a_j)
	{
		switch (a_j.type()) {
		case nlohmann::json::value_t::null:
			return py::none();
		case nlohmann::json::value_t::boolean:
			return py::bool_(a_j.get<bool>());
		case nlohmann::json::value_t::number_integer:
			return py::int_(a_j.get<std::int64_t>());
		case nlohmann::json::value_t::number_unsigned:
			return py::int_(a_j.get<std::uint64_t>());
		case nlohmann::json::value_t::number_float:
			return py::float_(a_j.get<double>());
		case nlohmann::json::value_t::string:
			return Utf8ToPyStr(a_j.get_ref<const std::string&>());
		case nlohmann::json::value_t::array:
			{
				py::list out(a_j.size());
				std::size_t i = 0;
				for (const auto& v : a_j) {
					out[i++] = JsonToPy(v);
				}
				return out;
			}
		case nlohmann::json::value_t::object:
			{
				py::dict out;
				for (const auto& [k, v] : a_j.items()) {
					out[Utf8ToPyStr(k)] = JsonToPy(v);
				}
				return out;
			}
		default:
			return py::none();
		}
	}
}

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
		// Never join under the loader lock (static destruction runs in DLL_PROCESS_DETACH).
		if (worker_.joinable()) {
			worker_.detach();
		}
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
			runtimeLoop.attr("bootstrap")(scriptsDirUtf8, Core::Paths::PathToUtf8(Core::Paths::GetDataRootDir()));

			ready_.store(true, std::memory_order_release);
			logger::info("PythonRuntime ready; scripts directory: '{}'", scriptsDirUtf8);
			Core::Diagnostics::GetSingleton()->Record("info", "PythonRuntime", "Python interpreter bootstrapped");

			const std::size_t batchSize = std::clamp<std::size_t>(cfg.eventBatchSize, 1, 512);
			constexpr auto kMinWait = std::chrono::milliseconds(1);
			constexpr auto kMaxWait = std::chrono::milliseconds(250);
			auto           waitSlice = std::chrono::milliseconds(50);
			auto           lastSweep = std::chrono::steady_clock::now();

			while (!stopRequested_.load(std::memory_order_acquire)) {
				std::vector<Engine::EventSnapshot> events;
				std::vector<std::string> changedFiles;
				{
					py::gil_scoped_release release;
					events = Engine::EventBridge::GetSingleton()->PopBatch(batchSize, waitSlice);
					changedFiles = FileWatcher::GetSingleton()->PopChangedFiles();
				}

				if (stopRequested_.load(std::memory_order_acquire)) {
					break;
				}

				const bool forceReload = reloadRequested_.exchange(false, std::memory_order_acq_rel);

				const double nowSec = pyMonotonic().cast<double>();
				// A stalled game thread (alt-tab / minimized) counts as paused: pause_in_menus timers
				// stop instead of polling a game that cannot answer.
				const bool   gamePaused = Engine::EventBridge::GetSingleton()->IsGamePaused() ||
				                        Engine::GameThreadDispatcher::GetSingleton()->IsGameThreadStalled();

				try {
					py::list eventsList(events.size());
					for (std::size_t i = 0; i < events.size(); ++i) {
						const auto& ev = events[i];
						py::dict    d;
						d["name"] = ev.name;
						d["source"] = ev.source;
						d["timestamp_ms"] = ev.timestampMs;
						d["session_gen"] = ev.sessionGen;
						d["payload"] = JsonToPy(ev.payload);
						eventsList[i] = std::move(d);
					}

					py::object next = runtimeLoop.attr("tick")(eventsList, changedFiles, nowSec, forceReload, gamePaused);
					double     nextSec = 0.05;
					if (!next.is_none()) {
						nextSec = next.cast<double>();
					}
					if (!std::isfinite(nextSec) || nextSec < 0.0) {
						nextSec = 0.05;
					}
					nextSec = std::min(nextSec, 1.0);
					auto ms = std::chrono::milliseconds(static_cast<std::int64_t>(nextSec * 1000.0));
					waitSlice = std::clamp(ms, kMinWait, kMaxWait);
				} catch (const py::error_already_set& pyErr) {
					logger::error("Python tick exception: {}", pyErr.what());
					auto* diag = Core::Diagnostics::GetSingleton();
					diag->AddPythonError();
					diag->Record("error", "PythonRuntime", pyErr.what());
					waitSlice = std::chrono::milliseconds(50);
				} catch (const std::exception& e) {
					// Never let a conversion error unwind out of the worker loop (that finalizes Python).
					logger::error("Python tick error: {}", e.what());
					Core::Diagnostics::GetSingleton()->Record("error", "PythonRuntime", e.what());
					waitSlice = std::chrono::milliseconds(50);
				}

				const auto steadyNow = std::chrono::steady_clock::now();
				if (steadyNow - lastSweep >= std::chrono::seconds(1)) {
					lastSweep = steadyNow;
					Papyrus::PythonCall::SweepTimeouts(std::chrono::seconds(30));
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
