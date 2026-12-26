#pragma once

#pragma warning(push)
#pragma warning(disable : 4127 4456 4457 4458 4459 4996)
#include <pybind11/pybind11.h>

#include "Runtime/PyText.h"
#pragma warning(pop)

#include <cstdint>
#include <functional>
#include <optional>

#include "Runtime/ScriptWatchdog.h"

namespace SPF::Engine
{
	struct FormSnapshot;
	struct Vec3;
}

namespace SPF::Runtime
{
	// Registers the built-in _spf_native module into CPython's inittab.
	// MUST be called ONLY AFTER PythonLoader::PreloadPythonDll() and BEFORE Py_InitializeFromConfig()!
	bool RegisterNativeEmbeddedModule();

	// Shared pybind11 dict converters and modular GameApi v5 registration
	pybind11::dict Vec3ToPyDict(const SPF::Engine::Vec3& a_v);
	pybind11::dict FormSnapshotToPyDict(const SPF::Engine::FormSnapshot& a_form);
	void           RegisterGameApiV5Bindings(pybind11::module_& a_module);

	// Reads for run_read_batch: called on the game thread; the result converts under the GIL.
	std::function<pybind11::object()> BatchRefDetails(std::uint32_t a_refId);
	std::function<pybind11::object()> BatchAiState(std::uint32_t a_actorId);

	// Releases the GIL for a game-thread round trip and pauses the script watchdog clock, so a
	// slow frame (cell load) is not billed to the calling script as handler time.
	class WorkerRelease
	{
	public:
		WorkerRelease() :
			suspended_(SPF::Runtime::ScriptWatchdog::GetSingleton()->Suspend())
		{}
		~WorkerRelease()
		{
			release_.reset();  // re-acquire the GIL first: Resume runs on the worker with the GIL
			if (suspended_) {
				SPF::Runtime::ScriptWatchdog::GetSingleton()->Resume();
			}
		}
		WorkerRelease(const WorkerRelease&) = delete;
		WorkerRelease& operator=(const WorkerRelease&) = delete;

	private:
		bool                                   suspended_;
		std::optional<pybind11::gil_scoped_release> release_{ std::in_place };
	};
}
