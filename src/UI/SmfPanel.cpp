#include "UI/SmfPanel.h"

#include "UI/ControlCenter.h"
#include "UI/SmfGui.h"

// Every Control Center tab is also a page of SKSE Menu Framework. The tabs draw through SmfGui,
// so the same code serves both our overlay and the framework's menu.
namespace SPF::UI::SmfPanel
{
	namespace
	{
		using Tab = ControlCenter::MenuTab;

		template <Tab K>
		void __stdcall Render()
		{
			ControlCenter::GetSingleton()->DrawTabInMenuFramework(K);
		}
	}

	bool Register()
	{
		if (!SmfGui::FrameworkLoaded()) {
			logger::info("[SMF] SKSE Menu Framework not found; using the built-in control center only.");
			return false;
		}
		// Section names stay English: they are registered once at startup, before the language is known.
		SmfGui::RegisterSection("Python Scrolls/Overview", &Render<Tab::kOverview>);
		SmfGui::RegisterSection("Python Scrolls/Modules & Mechanics", &Render<Tab::kModules>);
		SmfGui::RegisterSection("Python Scrolls/AI Assistant", &Render<Tab::kAgent>);
		SmfGui::RegisterSection("Python Scrolls/Scripts UI - MCM", &Render<Tab::kMcm>);
		SmfGui::RegisterSection("Python Scrolls/Events", &Render<Tab::kEvents>);
		SmfGui::RegisterSection("Python Scrolls/Diagnostics & Console", &Render<Tab::kDiagnostics>);
		SmfGui::RegisterSection("Python Scrolls/Inspector", &Render<Tab::kInspector>);
		SmfGui::RegisterSection("Python Scrolls/Papyrus Explorer", &Render<Tab::kPapyrus>);
		SmfGui::RegisterSection("Python Scrolls/Module Log", &Render<Tab::kModuleLog>);
		return true;
	}
}
