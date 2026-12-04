#pragma once

#pragma warning(push)
#pragma warning(disable : 4127 4456 4457 4458 4459 4996)
#include <pybind11/pybind11.h>
#pragma warning(pop)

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
}
