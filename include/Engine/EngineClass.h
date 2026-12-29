#pragma once

#include "PCH.h"

namespace SPF::Engine
{
	// MSVC RTTI class name behind a vtable (".?AVActor@@"), or nullptr when it is not a well-formed one.
	const char* VtableClassName(std::uintptr_t a_vtable);
	// The same for an object of the engine.
	const char* ClassNameOf(const void* a_object);
}
