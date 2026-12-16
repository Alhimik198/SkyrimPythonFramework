#pragma once

// Pages of The Elder Python Scrolls inside SKSE Menu Framework (when it is installed).
// The full Control Center (own ImGui overlay) keeps working either way.
namespace SPF::UI::SmfPanel
{
	// Call at kDataLoaded. Returns false when SKSEMenuFramework.dll is not loaded.
	bool Register();
}
