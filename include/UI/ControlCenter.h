#pragma once

#include "Runtime/RuntimeTelemetry.h"
#include "UI/CustomUiManager.h"
#include "UI/HotkeyInput.h"

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11RenderTargetView;
struct ImGuiContext;
struct ImFont;

namespace SPF::UI
{
	struct HotkeyBinding
	{
		std::uint32_t vk{ 0 };
		bool          shift{ false };
		bool          ctrl{ false };
		bool          alt{ false };
		std::string   owner;

		bool MatchesKey(std::uint32_t a_vk, bool a_shift, bool a_ctrl, bool a_alt) const noexcept
		{
			return vk == a_vk && shift == a_shift && ctrl == a_ctrl && alt == a_alt;
		}

		bool operator==(const HotkeyBinding&) const noexcept = default;
	};

	struct HotkeyChoice
	{
		std::uint32_t vk{ 0 };
		bool          shift{ false }, ctrl{ false }, alt{ false };

		bool operator==(const HotkeyChoice&) const noexcept = default;
	};

	class ControlCenter
	{
	public:
		enum class InputSource : std::uint8_t
		{
			kQueueHook,
			kSafetySink,
			kWndProc
		};

		static ControlCenter* GetSingleton();

		// Every frame and every input pass through these hooks, for all of SPF. a_draw = false: no
		// window and no overlay, the rest works.
		void Install(bool a_draw);
		void InstallInputHook();
		void VerifyHooksAtDataLoaded();
		void InstallFallbackInputSinkIfNeeded();
		void InstallSafetyInputSink();

		enum class MenuTab { kScripts, kAgent, kSettings, kDeveloper, kOverview, kPerformance, kEvents, kDiagnostics, kInspector, kPapyrus, kModuleLog };
		// Draws one Control Center tab inside SKSE Menu Framework (its ImGui context, via SmfGui).
		void DrawTabInMenuFramework(MenuTab a_tab);

		void SetOpen(bool a_open);
		// For scripts and AI assistants. What is empty stays as it is.
		void        ShowTab(std::string a_tab, std::string a_script);
		std::string CurrentTab() const;
		bool IsOpen() const noexcept;
		bool HasInteractiveUiOpen() const noexcept;
		bool OnlyChatOpen() const noexcept;  // the window for writing to the AI, and nothing else
		void ResetControlsOnLoad();
		void AddMouseWheel(float a_delta);

		void                       RegisterHotkey(std::uint32_t a_vk, bool a_shift, bool a_ctrl, bool a_alt, std::string a_owner = {});
		std::size_t                ClearHotkeysForOwner(std::string_view a_owner);
		void                       ClearRegisteredHotkeys();
		std::vector<HotkeyBinding> ListRegisteredHotkeys() const;
		static std::string         FormatHotkeyCombo(std::uint32_t a_vk, bool a_shift, bool a_ctrl, bool a_alt);
		bool                       HandleButtonEvent(
			const RE::ButtonEvent* a_btn,
			const ModifierState*   a_batchMods = nullptr,
			InputSource            a_source = InputSource::kQueueHook);
		bool HandleVirtualKeyDown(
			std::uint32_t a_vk,
			std::uint32_t a_scanCode,
			ModifierState a_mods,
			InputSource   a_source);
		void ProcessSafetySinkEvents(RE::InputEvent* const* a_events);
		bool IsInsideQueueHook() const noexcept;
		void MarkDirectInputAlive() noexcept;
		bool IsDirectInputActiveRecently() const noexcept;

	private:
		ControlCenter() = default;

		struct EndFrameHook
		{
			static void thunk(std::uint32_t a_windowID);
			static inline REL::Relocation<decltype(thunk)> orig;
		};

		struct ProcessInputQueueHook
		{
			static void thunk(
				RE::BSTEventSource<RE::InputEvent*>* a_dispatcher,
				RE::InputEvent* const*               a_events);
			static inline REL::Relocation<decltype(thunk)> orig;
		};

		struct ScopedContext
		{
			ImGuiContext* previous_{ nullptr };
			bool          switched_{ false };

			explicit ScopedContext(ImGuiContext* a_ours);
			~ScopedContext();
		};

		static LRESULT CALLBACK WndProcHook(HWND a_hwnd, UINT a_msg, WPARAM a_wParam, LPARAM a_lParam);

		void AttachWindowHook();
		void RaiseWindowHook(bool a_up);  // above the panels of other mods, so that letters come here first
		void TellMouseOver();  // for other mods that listen to the mouse, such as Krypton
		bool InitImGui();
		void RenderOverlay(
			bool a_controlOpen,
			bool a_interactive,
			bool a_inMainMenu,
			bool a_inMenu,
			bool a_gamePaused);
		void DrawTab(MenuTab a_tab);
		void DrawOverviewTab();
		void DrawScriptsTab();
		void DrawScriptGroup(const std::string& a_category, std::vector<const Runtime::RuntimeModuleSummary*> a_list, std::size_t a_total, bool a_filtered);
		void DrawScriptCard(const Runtime::RuntimeModuleSummary& a_mod);
		void DrawScriptHotkeys(const Runtime::RuntimeModuleSummary& a_mod);
		void DrawScriptMenu(const Runtime::RuntimeModuleSummary& a_mod);
		void DrawPage(const SurfaceSpec& a_page);
		void DrawSettingsTab();
		void DrawDeveloperTab();
		void DrawPerformanceTab();
		std::string Trouble() const;
		void        ShowTrouble();
		void        DrawTrouble();
		int         HotkeyUses(std::uint32_t a_vk, bool a_shift, bool a_ctrl, bool a_alt) const;
		int         DrawHotkeyPicker(HotkeyChoice& a_choice, const HotkeyChoice& a_now);
		void        ApplyScale();  // the size of the menu, when it was changed
		void DrawEventsTab();
		void DrawDiagnosticsTab();
		void DrawInspectorTab();
		void DrawPapyrusTab();
		void DrawModuleLogBody();
		void OpenModuleLog(const std::string& a_module);
		void DrawCustomWidgets(const SurfaceSpec& a_surface, bool a_interactive, bool a_form = false);
		void DrawHudSurfaces(float a_displayW, float a_displayH, bool a_inMenu, bool a_gamePaused);
		void DrawStandaloneWindows();
		void LockGameControls(bool a_lock);
		bool IsRegisteredHotkey(std::uint32_t a_vk, bool a_shift, bool a_ctrl, bool a_alt) const;
		bool HasAnyRegisteredHotkeyForVk(std::uint32_t a_vk) const;
		bool ProcessKeyDownCore(
			std::uint32_t a_vk,
			std::uint32_t a_scanCode,
			ModifierState a_effective,
			bool          a_diAvailable,
			ModifierState a_diMods,
			ModifierState a_winMods,
			InputSource   a_source);

		static inline WNDPROC origWndProc_{ nullptr };
		static inline std::atomic<WNDPROC> aboveWndProc_{ nullptr };

		ID3D11Device*           device_{ nullptr };
		ID3D11DeviceContext*    context_{ nullptr };
		HWND                    hwnd_{ nullptr };
		ImGuiContext*           imguiContext_{ nullptr };
		ID3D11RenderTargetView* cachedRtvPtr_{ nullptr };
		std::uint32_t           cachedRtvW_{ 0 };
		std::uint32_t           cachedRtvH_{ 0 };
		bool                    wasInteractiveOnFrame_{ false };
		bool                    mouseOver_{ false };      // the mouse is over a window of ours in this frame
		bool                    toldMouseOver_{ false };
		::ImFont*               monoFont_{ nullptr };
		std::atomic<bool>       textInputActive_{ false };
		std::string             selectedScript_;
		bool                    scrollToScript_{ false };
		float                   appliedScale_{ 0.0f };
		mutable std::mutex      tabMutex_;
		std::string             tab_, wantedTab_, wantedInner_, wantedScript_;

		std::uintptr_t endFrameSite_{ 0 };
		std::uintptr_t endFrameTrampolineTarget_{ 0 };
		std::uintptr_t inputQueueSite_{ 0 };
		std::uintptr_t inputQueueTrampolineTarget_{ 0 };

		std::atomic<bool>          hookInstalled_{ false };
		std::atomic<bool>          draw_{ true };
		std::atomic<bool>          inputHookInstalled_{ false };
		std::atomic<bool>          fallbackSinkInstalled_{ false };
		std::atomic<bool>          imguiInitialized_{ false };
		bool                       imguiInitFailed_{ false };
		std::atomic<bool>          panelOpen_{ false };
		std::atomic<float>         pendingWheel_{ 0.0f };
		std::atomic<int>           inQueueHookDepth_{ 0 };
		std::atomic<std::uint64_t> lastDirectInputTickMs_{ 0 };
		std::atomic<std::uint64_t> lastDiagLogTickMs_{ 0 };
		std::atomic<bool>          endFrameHeartbeatLogged_{ false };
		std::atomic<bool>          queueHookHeartbeatLogged_{ false };
		std::atomic<bool>          safetySinkActiveLogged_{ false };
		std::atomic<bool>          wndProcFallbackLogged_{ false };
		std::atomic<bool>          wndProcAttachedLogged_{ false };
		std::uint32_t              disabledControlFlags_{ 0 };

		mutable std::mutex         hotkeysMutex_;
		std::vector<HotkeyBinding> registeredHotkeys_;

		char        evalInputBuf_[512]{};
		char        inspectorHexBuf_[32]{ "0x14" };
		char        syntheticNameBuf_[128]{ "spf_test_event" };
		char        syntheticJsonBuf_[256]{ R"({"source":"ui"})" };
		char        eventsFilterBuf_[96]{};
		bool        eventsPaused_{ false };
		std::vector<Runtime::RecordedEventSummary> eventsFrozen_;
		char        diagFilterBuf_[96]{};
		bool        diagShowInfo_{ true };
		bool        diagShowWarn_{ true };
		bool        diagShowError_{ true };

		// Module Log window
		bool                                  moduleLogOpen_{ false };
		bool logInFramework_{ false };  // the log in place of the list, inside SKSE Menu Framework
		std::string                           moduleLogModule_;
		char                                  moduleLogFilter_[96]{};
		bool                                  moduleLogShow_[5]{ true, true, true, true, true };  // info, warn, error, event, system
		bool                                  moduleLogPaused_{ false };
		bool                                  moduleLogFollow_{ true };
		std::uint64_t                         moduleLogLastSeq_{ 0 };
		std::vector<Runtime::ModuleLogEntry>  moduleLogFrozen_;

		// Papyrus Explorer
		char                     papyrusScriptBuf_[128]{ "Debug" };
		char                     papyrusFilterBuf_[96]{};
		char                     papyrusArgsBuf_[512]{ "[]" };
		char                     papyrusTargetBuf_[32]{ "0x14" };
		std::string              papyrusDescribeJson_;
		std::mutex               describeMutex_;
		std::optional<std::string> describeResult_;   // filled on the game thread
		bool                     describeInFlight_{ false };
		bool                     refocusEval_{ false };
		void                     RequestDescribe(std::string a_script);
		std::string              papyrusSelectedFn_;
		bool                     papyrusSelectedIsGlobal_{ true };
		std::vector<std::string> papyrusLoadedScripts_;
		std::uint32_t            papyrusCallCounter_{ 0 };
	};
}
