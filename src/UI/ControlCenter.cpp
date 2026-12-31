#include "Engine/BodyDrag.h"
#include "Engine/Observe.h"
#include "Engine/GameApi.h"
#include "Engine/MoreEvents.h"
#include "Engine/NpcControl.h"
#include "Engine/PlayerControl.h"
#include "Engine/PlayerView.h"
#include "Engine/Highlight.h"
#include "Engine/ProjectileWatcher.h"
#include "Engine/Question.h"
#include "Engine/QuietNpcs.h"
#include "Engine/Subtitles.h"
#include "UI/AgentChat.h"
#include "UI/VoiceInput.h"
#include "UI/AgentTab.h"
#include "UI/ControlCenter.h"
#include "UI/Localization.h"
#include "UI/ScriptEditor.h"
#include "UI/SmfGui.h"
#include "UI/Style.h"
#include "Core/Config.h"
#include "Core/Diagnostics.h"
#include "Core/PatchGuard.h"
#include "Core/StringUtils.h"
#include "Core/Paths.h"
#include "Engine/CombatRuleEngine.h"
#include "Engine/EventBridge.h"
#include "Engine/GameThreadDispatcher.h"
#include "Papyrus/PapyrusBridge.h"
#include "Persistence/StorageEngine.h"
#include "Runtime/PluginRegistry.h"
#include "Runtime/PythonRuntime.h"
#include "Runtime/RuntimeTelemetry.h"

#include <d3d11.h>

#pragma warning(push)
#pragma warning(disable : 4127 4244 4996)
#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>
#pragma warning(pop)

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace
{
	// "Dark Orange" theme: charcoal panels, beveled gray controls, orange accents.
	void ApplyDarkOrangeTheme(ImGuiStyle& a_style)
	{
		a_style.WindowRounding = 6.0f;
		a_style.ChildRounding = 5.0f;
		a_style.FrameRounding = 5.0f;
		a_style.PopupRounding = 5.0f;
		a_style.GrabRounding = 10.0f;  // round slider knobs
		a_style.ScrollbarRounding = 8.0f;
		a_style.TabRounding = 5.0f;
		a_style.WindowBorderSize = 1.0f;
		a_style.FrameBorderSize = 1.0f;
		a_style.PopupBorderSize = 1.0f;
		a_style.TabBorderSize = 1.0f;
		a_style.TabBarBorderSize = 2.0f;
		a_style.GrabMinSize = 14.0f;
		a_style.WindowPadding = ImVec2(10.0f, 10.0f);
		a_style.FramePadding = ImVec2(8.0f, 5.0f);
		a_style.ItemSpacing = ImVec2(8.0f, 6.0f);
		a_style.WindowTitleAlign = ImVec2(0.02f, 0.5f);

		const ImVec4 orange{ 0.96f, 0.52f, 0.13f, 1.00f };
		const ImVec4 orangeHi{ 1.00f, 0.62f, 0.25f, 1.00f };
		const ImVec4 orangeDim{ 0.80f, 0.42f, 0.10f, 1.00f };
		auto         gray = [](float v, float a = 1.0f) { return ImVec4{ v, v, v, a }; };

		ImVec4* c = a_style.Colors;
		c[ImGuiCol_Text] = gray(0.86f);
		c[ImGuiCol_TextDisabled] = gray(0.56f);
		c[ImGuiCol_WindowBg] = ImVec4{ 0.12f, 0.12f, 0.12f, 0.97f };
		c[ImGuiCol_ChildBg] = ImVec4{ 0.10f, 0.10f, 0.10f, 0.60f };
		c[ImGuiCol_PopupBg] = ImVec4{ 0.11f, 0.11f, 0.11f, 0.98f };
		c[ImGuiCol_Border] = gray(0.30f, 0.70f);
		c[ImGuiCol_BorderShadow] = gray(0.0f, 0.40f);
		c[ImGuiCol_FrameBg] = gray(0.07f);  // recessed tracks (sliders, inputs, bars)
		c[ImGuiCol_FrameBgHovered] = gray(0.15f);
		c[ImGuiCol_FrameBgActive] = gray(0.19f);
		c[ImGuiCol_TitleBg] = gray(0.09f);
		c[ImGuiCol_TitleBgActive] = gray(0.14f);
		c[ImGuiCol_TitleBgCollapsed] = gray(0.09f, 0.80f);
		c[ImGuiCol_MenuBarBg] = gray(0.15f);
		c[ImGuiCol_ScrollbarBg] = gray(0.08f, 0.60f);
		c[ImGuiCol_ScrollbarGrab] = gray(0.30f);
		c[ImGuiCol_ScrollbarGrabHovered] = gray(0.38f);
		c[ImGuiCol_ScrollbarGrabActive] = orangeDim;
		c[ImGuiCol_CheckMark] = orange;
		c[ImGuiCol_SliderGrab] = gray(0.30f);
		c[ImGuiCol_SliderGrabActive] = orange;
		c[ImGuiCol_Button] = gray(0.24f);
		c[ImGuiCol_ButtonHovered] = gray(0.31f);
		c[ImGuiCol_ButtonActive] = orangeDim;
		c[ImGuiCol_Header] = gray(0.22f);
		c[ImGuiCol_HeaderHovered] = ImVec4{ 0.96f, 0.52f, 0.13f, 0.35f };
		c[ImGuiCol_HeaderActive] = ImVec4{ 0.96f, 0.52f, 0.13f, 0.55f };
		c[ImGuiCol_Separator] = gray(0.28f);
		c[ImGuiCol_SeparatorHovered] = orangeDim;
		c[ImGuiCol_SeparatorActive] = orange;
		c[ImGuiCol_ResizeGrip] = gray(0.30f, 0.40f);
		c[ImGuiCol_ResizeGripHovered] = orangeDim;
		c[ImGuiCol_ResizeGripActive] = orange;
		c[ImGuiCol_Tab] = gray(0.17f);
		c[ImGuiCol_TabHovered] = gray(0.30f);
		c[ImGuiCol_TabSelected] = gray(0.27f);
		c[ImGuiCol_TabSelectedOverline] = orange;
		c[ImGuiCol_TabDimmed] = gray(0.14f);
		c[ImGuiCol_TabDimmedSelected] = gray(0.22f);
		c[ImGuiCol_TabDimmedSelectedOverline] = orangeDim;
		c[ImGuiCol_PlotLines] = orange;
		c[ImGuiCol_PlotLinesHovered] = orangeHi;
		c[ImGuiCol_PlotHistogram] = orange;  // progress bars
		c[ImGuiCol_PlotHistogramHovered] = orangeHi;
		c[ImGuiCol_TableHeaderBg] = gray(0.18f);
		c[ImGuiCol_TableBorderStrong] = gray(0.30f);
		c[ImGuiCol_TableBorderLight] = gray(0.22f);
		c[ImGuiCol_TableRowBg] = gray(0.0f, 0.0f);
		c[ImGuiCol_TableRowBgAlt] = gray(1.0f, 0.03f);
		c[ImGuiCol_TextSelectedBg] = ImVec4{ 0.96f, 0.52f, 0.13f, 0.35f };
		c[ImGuiCol_DragDropTarget] = orange;
		c[ImGuiCol_NavCursor] = orange;
		c[ImGuiCol_ModalWindowDimBg] = gray(0.0f, 0.55f);
	}
}

namespace SPF::UI
{
	// Tabs draw through SmfGui: our own ImGui normally, SKSE Menu Framework's inside its ScopedFramework.
	namespace G = SmfGui;

	namespace
	{
		std::uint32_t ScanCodeToVk(std::uint32_t a_scanCode) noexcept
		{
			if (const auto vk = ScanCodeToVkPure(a_scanCode); vk != 0) {
				return vk;
			}
			return ::MapVirtualKeyW(a_scanCode, MAPVK_VSC_TO_VK_EX);
		}

		std::string VkToKeyName(std::uint32_t a_vk)
		{
			if (a_vk >= VK_F1 && a_vk <= VK_F12) {
				return std::format("F{}", 1 + (a_vk - VK_F1));
			}
			if (a_vk >= 'A' && a_vk <= 'Z') {
				return std::string(1, static_cast<char>(a_vk));
			}
			if (a_vk >= '0' && a_vk <= '9') {
				return std::string(1, static_cast<char>(a_vk));
			}
			if (a_vk >= VK_NUMPAD0 && a_vk <= VK_NUMPAD9) {
				return std::format("NUM{}", a_vk - VK_NUMPAD0);
			}
			switch (a_vk) {
			case VK_ESCAPE: return "ESC";
			case VK_BACK: return "BACKSPACE";
			case VK_SPACE: return "SPACE";
			case VK_TAB: return "TAB";
			case VK_RETURN: return "ENTER";
			case VK_PAUSE: return "PAUSE";
			case VK_CAPITAL: return "CAPSLOCK";
			case VK_PRIOR: return "PGUP";
			case VK_NEXT: return "PGDN";
			case VK_SNAPSHOT: return "PRINTSCREEN";
			case VK_LEFT: return "LEFT";
			case VK_UP: return "UP";
			case VK_RIGHT: return "RIGHT";
			case VK_DOWN: return "DOWN";
			case VK_INSERT: return "INSERT";
			case VK_DELETE: return "DELETE";
			case VK_HOME: return "HOME";
			case VK_END: return "END";
			case VK_OEM_1: return ";";  // by the places of a US keyboard
			case VK_OEM_2: return "/";
			case VK_OEM_3: return "`";
			case VK_OEM_4: return "[";
			case VK_OEM_5: return "\\";
			case VK_OEM_6: return "]";
			case VK_OEM_7: return "'";
			case VK_OEM_COMMA: return ",";
			case VK_OEM_PERIOD: return ".";
			case VK_OEM_MINUS: return "-";
			case VK_OEM_PLUS: return "=";
			default: return std::format("0x{:X}", a_vk);
			}
		}

		// Keys offered by the hotkey editor: F1-F12, A-Z, 0-9, numpad, navigation block.
		std::string FormatCombo(std::uint32_t a_vk, bool a_shift, bool a_ctrl, bool a_alt)
		{
			std::string out;
			if (a_ctrl) out += "Ctrl+";
			if (a_shift) out += "Shift+";
			if (a_alt) out += "Alt+";
			out += VkToKeyName(a_vk);
			return out;
		}

		const char* InputSourceName(ControlCenter::InputSource a_src) noexcept
		{
			switch (a_src) {
			case ControlCenter::InputSource::kQueueHook: return "QueueHook";
			case ControlCenter::InputSource::kSafetySink: return "SafetySink";
			case ControlCenter::InputSource::kWndProc: return "WndProc";
			default: return "Unknown";
			}
		}

		std::uintptr_t ReadRelCallTarget(std::uintptr_t a_site) noexcept
		{
			if (!Core::IsRelCallSite(a_site)) {
				return 0;
			}
			std::int32_t rel = 0;
			std::memcpy(&rel, reinterpret_cast<const std::uint8_t*>(a_site) + 1, sizeof(rel));
			return static_cast<std::uintptr_t>(
				static_cast<std::intptr_t>(a_site) + 5 + static_cast<std::intptr_t>(rel));
		}

		bool ShouldLogDiagnosticNow(std::atomic<std::uint64_t>& a_lastTickMs, std::uint64_t a_minIntervalMs = 500ull) noexcept
		{
			const std::uint64_t now = ::GetTickCount64();
			std::uint64_t       prev = a_lastTickMs.load(std::memory_order_relaxed);
			if (now >= prev && (now - prev) < a_minIntervalMs) {
				return false;
			}
			return a_lastTickMs.compare_exchange_strong(prev, now, std::memory_order_acq_rel);
		}

		ModifierState ReadWin32Modifiers() noexcept
		{
			auto isDown = [](int a_vk) noexcept -> bool {
				return (::GetAsyncKeyState(a_vk) & 0x8000) != 0;
			};
			return ModifierState{
				isDown(VK_SHIFT) || isDown(VK_LSHIFT) || isDown(VK_RSHIFT),
				isDown(VK_CONTROL) || isDown(VK_LCONTROL) || isDown(VK_RCONTROL),
				isDown(VK_MENU) || isDown(VK_LMENU) || isDown(VK_RMENU)
			};
		}

		bool ReadDirectInputModifiers(ModifierState& a_out) noexcept
		{
			auto* idm = RE::BSInputDeviceManager::GetSingleton();
			if (!idm) return false;
			auto* kb = idm->GetKeyboard();
			if (!kb || !kb->IsEnabled()) return false;

			using Key = RE::BSKeyboardDevice::Key;
			a_out.shift = kb->IsPressed(Key::kLeftShift) || kb->IsPressed(Key::kRightShift);
			a_out.ctrl = kb->IsPressed(Key::kLeftControl) || kb->IsPressed(Key::kRightControl);
			a_out.alt = kb->IsPressed(Key::kLeftAlt) || kb->IsPressed(Key::kRightAlt);
			return true;
		}

		ModifierState ScanBatchModifiers(RE::InputEvent* a_head) noexcept
		{
			ModifierState mods;
			using Key = RE::BSKeyboardDevice::Key;
			for (auto* cur = a_head; cur != nullptr; cur = cur->next) {
				const auto* btn = cur->AsButtonEvent();
				if (!btn || btn->GetDevice() != RE::INPUT_DEVICE::kKeyboard || !btn->IsPressed()) {
					continue;
				}
				const auto code = btn->GetIDCode();
				if (code == Key::kLeftShift || code == Key::kRightShift) {
					mods.shift = true;
				} else if (code == Key::kLeftControl || code == Key::kRightControl) {
					mods.ctrl = true;
				} else if (code == Key::kLeftAlt || code == Key::kRightAlt) {
					mods.alt = true;
				}
			}
			return mods;
		}

		struct ScopedQueueHookGuard
		{
			std::atomic<int>& depth;
			explicit ScopedQueueHookGuard(std::atomic<int>& a_d) noexcept : depth(a_d)
			{
				depth.fetch_add(1, std::memory_order_acq_rel);
			}
			~ScopedQueueHookGuard()
			{
				depth.fetch_sub(1, std::memory_order_acq_rel);
			}
		};

		class SafetyInputSink final : public RE::BSTEventSink<RE::InputEvent*>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(
				RE::InputEvent* const*               a_events,
				RE::BSTEventSource<RE::InputEvent*>*) override
			{
				ControlCenter::GetSingleton()->ProcessSafetySinkEvents(a_events);
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	ControlCenter::ScopedContext::ScopedContext(ImGuiContext* a_ours)
	{
		if (!a_ours) return;
		previous_ = ImGui::GetCurrentContext();
		if (previous_ != a_ours) {
			ImGui::SetCurrentContext(a_ours);
			switched_ = true;
		}
	}

	ControlCenter::ScopedContext::~ScopedContext()
	{
		if (switched_) {
			ImGui::SetCurrentContext(previous_);
		}
	}

	namespace
	{
		struct TabEntry
		{
			std::string_view       id;
			const char*            label;
			ControlCenter::MenuTab tab;
		};
#define T(a_text) a_text  // names for the language files; translated where they are drawn
		constexpr std::array kTabs{
			TabEntry{ "scripts", T("Scripts"), ControlCenter::MenuTab::kScripts },
			TabEntry{ "ai", T("AI Assistant"), ControlCenter::MenuTab::kAgent },
			TabEntry{ "settings", T("Settings"), ControlCenter::MenuTab::kSettings },
			TabEntry{ "developer", T("For developers"), ControlCenter::MenuTab::kDeveloper }
		};
		constexpr std::array kDeveloperTabs{
			TabEntry{ "overview", T("State"), ControlCenter::MenuTab::kOverview },
			TabEntry{ "performance", T("Performance"), ControlCenter::MenuTab::kPerformance },
			TabEntry{ "events", T("Events"), ControlCenter::MenuTab::kEvents },
			TabEntry{ "diagnostics", T("Console"), ControlCenter::MenuTab::kDiagnostics },
			TabEntry{ "inspector", T("Inspector"), ControlCenter::MenuTab::kInspector },
			TabEntry{ "papyrus", T("Papyrus Explorer"), ControlCenter::MenuTab::kPapyrus }
		};
#undef T
	}

	ControlCenter* ControlCenter::GetSingleton()
	{
		static ControlCenter instance;
		return &instance;
	}

	void ControlCenter::Install(bool a_draw)
	{
		draw_.store(a_draw, std::memory_order_release);
		if (!hookInstalled_.exchange(true, std::memory_order_acq_rel)) {
			if (REL::Module::IsVR()) {
				logger::warn("[UI::ControlCenter] VR runtime detected; DX11 EndFrame hook skipped.");
				hookInstalled_.store(false, std::memory_order_release);
			} else {
				try {
					REL::Relocation<std::uintptr_t> target{ RELOCATION_ID(75461, 77246), 0x9 };
					if (!Core::IsRelCallSite(target.address())) {
						hookInstalled_.store(false, std::memory_order_release);
						logger::error("[UI::ControlCenter] Renderer::End+0x9 is not a valid CALL site; ImGui overlay disabled.");
					} else {
						EndFrameHook::orig = SKSE::GetTrampoline().write_call<5>(target.address(), EndFrameHook::thunk);
						endFrameSite_ = target.address();
						endFrameTrampolineTarget_ = ReadRelCallTarget(target.address());
						logger::info("[UI::ControlCenter] Hooked BSGraphics::Renderer::End+0x9 (0x{:X}, trampoline=0x{:X}).", target.address(), endFrameTrampolineTarget_);
					}
				} catch (const std::exception& e) {
					hookInstalled_.store(false, std::memory_order_release);
					logger::error("[UI::ControlCenter] Install exception: {}", e.what());
				}
			}
		}

		InstallInputHook();
	}

	void ControlCenter::InstallInputHook()
	{
		if (inputHookInstalled_.load(std::memory_order_acquire) || REL::Module::IsVR()) {
			return;
		}
		try {
			REL::Relocation<std::uintptr_t> target{ RELOCATION_ID(67315, 68617) };
			const auto site = target.address() + REL::Relocate(0x7B, 0x7B);
			if (!Core::IsRelCallSite(site)) {
				logger::warn("[UI::ControlCenter] ProcessInputQueue+0x7B invalid; will rely on SafetyInputSink + WndProcHook.");
				return;
			}
			ProcessInputQueueHook::orig = SKSE::GetTrampoline().write_call<5>(site, ProcessInputQueueHook::thunk);
			inputQueueSite_ = site;
			inputQueueTrampolineTarget_ = ReadRelCallTarget(site);
			inputHookInstalled_.store(true, std::memory_order_release);
			const auto cfg = Core::ConfigManager::GetSingleton()->Get();
			logger::info(
				"[UI::ControlCenter] Hooked ProcessInputQueue+0x7B (0x{:X}, trampoline=0x{:X}), panel toggle={}.",
				site,
				inputQueueTrampolineTarget_,
				FormatCombo(cfg.uiToggleVk, cfg.uiToggleShift, cfg.uiToggleCtrl, cfg.uiToggleAlt));
		} catch (const std::exception& e) {
			logger::warn("[UI::ControlCenter] ProcessInputQueue hook exception ({}); will rely on SafetyInputSink + WndProcHook.", e.what());
		}
	}

	void ControlCenter::VerifyHooksAtDataLoaded()
	{
		if (REL::Module::IsVR()) {
			return;
		}
		auto inspectSite = [](std::uintptr_t a_site, std::uintptr_t a_expectedTarget, const char* a_name) {
			if (a_site == 0) {
				logger::warn("[UI::ControlCenter] Hook verify ({}): not installed.", a_name);
				return;
			}
			MEMORY_BASIC_INFORMATION mbi{};
			if (::VirtualQuery(reinterpret_cast<LPCVOID>(a_site), &mbi, sizeof(mbi)) == 0 ||
				mbi.State != MEM_COMMIT) {
				logger::warn("[UI::ControlCenter] Hook verify ({} @ 0x{:X}): uncommitted memory!", a_name, a_site);
				return;
			}
			const std::uint8_t   opcode = *reinterpret_cast<const std::uint8_t*>(a_site);
			const std::uintptr_t curTarget = ReadRelCallTarget(a_site);
			if (opcode != 0xE8) {
				logger::warn(
					"[UI::ControlCenter] Hook verify ({} @ 0x{:X}): OVERWRITTEN! opcode=0x{:02X} (expected 0xE8), expectedTarget=0x{:X}.",
					a_name,
					a_site,
					opcode,
					a_expectedTarget);
			} else if (curTarget != a_expectedTarget) {
				logger::info(
					"[UI::ControlCenter] Hook verify ({} @ 0x{:X}): OK (chained after another plugin: curTarget=0x{:X}, ours=0x{:X}).",
					a_name,
					a_site,
					curTarget,
					a_expectedTarget);
			} else {
				logger::info(
					"[UI::ControlCenter] Hook verify ({} @ 0x{:X}): OK (head of call chain, target=0x{:X}).",
					a_name,
					a_site,
					curTarget);
			}
		};

		inspectSite(inputQueueSite_, inputQueueTrampolineTarget_, "ProcessInputQueue+0x7B");
		inspectSite(endFrameSite_, endFrameTrampolineTarget_, "Renderer::End+0x9");
	}

	void ControlCenter::InstallFallbackInputSinkIfNeeded()
	{
		InstallSafetyInputSink();
	}

	void ControlCenter::InstallSafetyInputSink()
	{
		if (fallbackSinkInstalled_.exchange(true, std::memory_order_acq_rel)) {
			return;
		}
		if (auto* idm = RE::BSInputDeviceManager::GetSingleton(); idm) {
			static SafetyInputSink s_sink;
			idm->AddEventSink(&s_sink);
			const auto cfg = Core::ConfigManager::GetSingleton()->Get();
			logger::info(
				"[UI::ControlCenter] Safety BSInputDeviceManager sink active (always-on dedup layer, queueHook={}), panel toggle={}.",
				inputHookInstalled_.load(std::memory_order_acquire),
				FormatCombo(cfg.uiToggleVk, cfg.uiToggleShift, cfg.uiToggleCtrl, cfg.uiToggleAlt));
		} else {
			fallbackSinkInstalled_.store(false, std::memory_order_release);
			logger::warn("[UI::ControlCenter] BSInputDeviceManager unavailable at kDataLoaded; safety sink not installed.");
		}
	}

	void ControlCenter::SetOpen(bool a_open)
	{
		if (a_open) AgentChat::SetOpen(false);
		panelOpen_.store(a_open, std::memory_order_release);
		pendingWheel_.store(0.0f, std::memory_order_release);
	}

	bool ControlCenter::IsOpen() const noexcept
	{
		return panelOpen_.load(std::memory_order_acquire);
	}

	bool ControlCenter::HasInteractiveUiOpen() const noexcept
	{
		return draw_.load(std::memory_order_acquire) && (IsOpen() || AgentChat::IsOpen() || CustomUiManager::GetSingleton()->HasAnyVisibleInteractiveWindow());
	}

	bool ControlCenter::OnlyChatOpen() const noexcept
	{
		return draw_.load(std::memory_order_acquire) && AgentChat::IsOpen() && !IsOpen() && !CustomUiManager::GetSingleton()->HasAnyVisibleInteractiveWindow();
	}

	void ControlCenter::ResetControlsOnLoad()
	{
		AgentChat::SetOpen(false);
		panelOpen_.store(false, std::memory_order_release);
		pendingWheel_.store(0.0f, std::memory_order_release);
		wasInteractiveOnFrame_ = false;
		disabledControlFlags_ = 0;
		cachedRtvPtr_ = nullptr;
		cachedRtvW_ = 0;
		cachedRtvH_ = 0;
	}

	void ControlCenter::AddMouseWheel(float a_delta)
	{
		float expected = pendingWheel_.load(std::memory_order_relaxed);
		while (!pendingWheel_.compare_exchange_weak(expected, expected + a_delta, std::memory_order_relaxed)) {
		}
	}

	void ControlCenter::RegisterHotkey(std::uint32_t a_vk, bool a_shift, bool a_ctrl, bool a_alt, std::string a_owner)
	{
		if (a_vk == 0) return;
		const HotkeyBinding binding{ a_vk, a_shift, a_ctrl, a_alt, std::move(a_owner) };
		bool added = false;
		{
			std::scoped_lock lk(hotkeysMutex_);
			if (std::find(registeredHotkeys_.begin(), registeredHotkeys_.end(), binding) == registeredHotkeys_.end()) {
				registeredHotkeys_.push_back(binding);
				added = true;
			}
		}
		if (added) {
			if (binding.owner.empty()) {
				logger::info("[UI::ControlCenter] Registered Python hotkey: {}", FormatCombo(a_vk, a_shift, a_ctrl, a_alt));
			} else {
				logger::info("[UI::ControlCenter] Registered Python hotkey: {} (owner='{}')", FormatCombo(a_vk, a_shift, a_ctrl, a_alt), binding.owner);
			}
		}
	}

	std::size_t ControlCenter::ClearHotkeysForOwner(std::string_view a_owner)
	{
		if (a_owner.empty()) return 0;
		std::size_t removed = 0;
		{
			std::scoped_lock lk(hotkeysMutex_);
			const auto       before = registeredHotkeys_.size();
			std::erase_if(registeredHotkeys_, [a_owner](const HotkeyBinding& a_b) {
				return a_b.owner == a_owner;
			});
			removed = before - registeredHotkeys_.size();
		}
		if (removed > 0) {
			logger::info("[UI::ControlCenter] Cleared {} Python hotkey(s) for owner '{}'.", removed, a_owner);
		}
		return removed;
	}

	void ControlCenter::ClearRegisteredHotkeys()
	{
		std::scoped_lock lk(hotkeysMutex_);
		registeredHotkeys_.clear();
	}

	std::vector<HotkeyBinding> ControlCenter::ListRegisteredHotkeys() const
	{
		std::scoped_lock lk(hotkeysMutex_);
		return registeredHotkeys_;
	}

	std::string ControlCenter::FormatHotkeyCombo(std::uint32_t a_vk, bool a_shift, bool a_ctrl, bool a_alt)
	{
		return FormatCombo(a_vk, a_shift, a_ctrl, a_alt);
	}

	bool ControlCenter::IsRegisteredHotkey(std::uint32_t a_vk, bool a_shift, bool a_ctrl, bool a_alt) const
	{
		std::scoped_lock lk(hotkeysMutex_);
		return std::any_of(registeredHotkeys_.begin(), registeredHotkeys_.end(), [&](const HotkeyBinding& a_b) {
			return a_b.MatchesKey(a_vk, a_shift, a_ctrl, a_alt);
		});
	}

	bool ControlCenter::HasAnyRegisteredHotkeyForVk(std::uint32_t a_vk) const
	{
		std::scoped_lock lk(hotkeysMutex_);
		return std::any_of(registeredHotkeys_.begin(), registeredHotkeys_.end(), [a_vk](const HotkeyBinding& a_b) {
			return a_b.vk == a_vk;
		});
	}

	bool ControlCenter::IsInsideQueueHook() const noexcept
	{
		return inQueueHookDepth_.load(std::memory_order_acquire) > 0;
	}

	void ControlCenter::MarkDirectInputAlive() noexcept
	{
		lastDirectInputTickMs_.store(::GetTickCount64(), std::memory_order_release);
	}

	bool ControlCenter::IsDirectInputActiveRecently() const noexcept
	{
		const std::uint64_t last = lastDirectInputTickMs_.load(std::memory_order_acquire);
		if (last == 0ull) {
			return false;
		}
		const std::uint64_t now = ::GetTickCount64();
		return now >= last && (now - last) <= 1500ull;
	}

	void ControlCenter::ProcessSafetySinkEvents(RE::InputEvent* const* a_events)
	{
		if (!a_events || IsInsideQueueHook()) {
			return;
		}
		if (auto* ui = RE::UI::GetSingleton(); ui && ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME)) {
			return;
		}

		MarkDirectInputAlive();
		if (*a_events != nullptr && !safetySinkActiveLogged_.exchange(true, std::memory_order_acq_rel)) {
			logger::warn("[UI::ControlCenter] SafetyInputSink handled input (ProcessInputQueueHook was bypassed!).");
		}

		const ModifierState batchMods = ScanBatchModifiers(*a_events);
		const bool          interactive = HasInteractiveUiOpen();
		for (auto* cur = *a_events; cur != nullptr; cur = cur->next) {
			const auto* btn = cur->AsButtonEvent();
			if (!btn || !btn->IsDown()) {
				continue;
			}
			if (!HandleButtonEvent(btn, &batchMods, InputSource::kSafetySink) && interactive &&
				btn->GetDevice() == RE::INPUT_DEVICE::kMouse) {
				if (btn->GetIDCode() == RE::BSWin32MouseDevice::Key::kWheelUp) {
					AddMouseWheel(1.0f);
				} else if (btn->GetIDCode() == RE::BSWin32MouseDevice::Key::kWheelDown) {
					AddMouseWheel(-1.0f);
				}
			}
		}
	}

	bool ControlCenter::HandleButtonEvent(
		const RE::ButtonEvent* a_btn,
		const ModifierState*   a_batchMods,
		InputSource            a_source)
	{
		if (!a_btn || !a_btn->IsDown()) return false;
		if (a_btn->GetDevice() != RE::INPUT_DEVICE::kKeyboard) return false;

		const std::uint32_t scanCode = a_btn->GetIDCode();
		Engine::NpcControl::OnPlayerKey(scanCode);
		const std::uint32_t vk = ScanCodeToVk(scanCode);
		if (vk == 0) return false;

		ModifierState      diMods{};
		const bool         diAvailable = ReadDirectInputModifiers(diMods);
		const ModifierState batchMods = a_batchMods ? *a_batchMods : ModifierState{};
		const ModifierState winMods = ReadWin32Modifiers();
		const ModifierState effective = ResolveEffectiveModifiers(diAvailable, diMods, batchMods, winMods);
		const ModifierState diCombined{
			diMods.shift || batchMods.shift,
			diMods.ctrl || batchMods.ctrl,
			diMods.alt || batchMods.alt
		};

		return ProcessKeyDownCore(vk, scanCode, effective, diAvailable, diCombined, winMods, a_source);
	}

	bool ControlCenter::HandleVirtualKeyDown(
		std::uint32_t a_vk,
		std::uint32_t a_scanCode,
		ModifierState a_mods,
		InputSource   a_source)
	{
		if (a_vk == 0 ||
			a_vk == VK_SHIFT || a_vk == VK_LSHIFT || a_vk == VK_RSHIFT ||
			a_vk == VK_CONTROL || a_vk == VK_LCONTROL || a_vk == VK_RCONTROL ||
			a_vk == VK_MENU || a_vk == VK_LMENU || a_vk == VK_RMENU ||
			a_vk == VK_LWIN || a_vk == VK_RWIN) {
			return false;
		}
		return ProcessKeyDownCore(a_vk, a_scanCode, a_mods, false, ModifierState{}, a_mods, a_source);
	}

	bool ControlCenter::ProcessKeyDownCore(
		std::uint32_t a_vk,
		std::uint32_t a_scanCode,
		ModifierState a_effective,
		bool          a_diAvailable,
		ModifierState a_diMods,
		ModifierState a_winMods,
		InputSource   a_source)
	{
		const auto cfg = Core::ConfigManager::GetSingleton()->Get();
		const bool watched = (cfg.uiEnabled && a_vk == cfg.uiToggleVk) || HasAnyRegisteredHotkeyForVk(a_vk);

		if (watched && a_diAvailable && ModifiersDisagree(a_diMods, a_winMods) &&
			ShouldLogDiagnosticNow(lastDiagLogTickMs_)) {
			logger::info(
				"[UI::ControlCenter] Modifier discrepancy on {} (scan=0x{:X}): di(S={},C={},A={}) vs win(S={},C={},A={}) -> effective(S={},C={},A={})",
				VkToKeyName(a_vk),
				a_scanCode,
				a_diMods.shift,
				a_diMods.ctrl,
				a_diMods.alt,
				a_winMods.shift,
				a_winMods.ctrl,
				a_winMods.alt,
				a_effective.shift,
				a_effective.ctrl,
				a_effective.alt);
		}

		if (cfg.uiEnabled &&
			a_vk == cfg.uiToggleVk &&
			a_effective.shift == cfg.uiToggleShift &&
			a_effective.ctrl == cfg.uiToggleCtrl &&
			a_effective.alt == cfg.uiToggleAlt) {
			const bool nextOpen = !IsOpen();
			SetOpen(nextOpen);
			logger::info(
				"[UI::ControlCenter] Panel {} via {} (src={}, di={}/{}/{}, win={}/{}/{})",
				nextOpen ? "opened" : "closed",
				FormatCombo(a_vk, a_effective.shift, a_effective.ctrl, a_effective.alt),
				InputSourceName(a_source),
				a_diMods.shift,
				a_diMods.ctrl,
				a_diMods.alt,
				a_winMods.shift,
				a_winMods.ctrl,
				a_winMods.alt);
			return true;
		}

		const auto chatKey = AgentChat::Key();
		const bool isChatKey = a_vk == chatKey.vk && a_effective.shift == chatKey.shift && a_effective.ctrl == chatKey.ctrl && a_effective.alt == chatKey.alt;
		const auto talkKey = VoiceInput::Key();
		const bool isTalkKey = a_vk == talkKey.vk && a_effective.shift == talkKey.shift && a_effective.ctrl == talkKey.ctrl && a_effective.alt == talkKey.alt;
		if (AgentChat::IsOpen()) {
			// A key that writes something cannot close the window: it is needed in the text.
			const bool writes = !chatKey.ctrl && !chatKey.alt && !(a_vk >= VK_F1 && a_vk <= VK_F12);
			if (a_vk == VK_ESCAPE || (isChatKey && !writes)) AgentChat::SetOpen(false);
			else if (isTalkKey && (talkKey.ctrl || talkKey.alt || (a_vk >= VK_F1 && a_vk <= VK_F12))) VoiceInput::Begin();
			return true;
		}

		if (IsOpen()) {
			// Esc while typing (script editor, filters) belongs to the text field, not the panel.
			if (a_vk == VK_ESCAPE && !textInputActive_.load(std::memory_order_relaxed) && !ScriptEditor::Get().IsDirty()) {
				SetOpen(false);
				return true;
			}
			return true;
		}

		if (CustomUiManager::GetSingleton()->HasAnyVisibleInteractiveWindow()) {
			if (a_vk == VK_ESCAPE) {
				for (const auto& [hiddenId, owner] : CustomUiManager::GetSingleton()->HideAllInteractiveWindows()) {
					Engine::EventBridge::GetSingleton()->EmitSyntheticEvent(
						"ui_window_closed",
						"ui",
						nlohmann::json{ { "surface_id", hiddenId }, { "owner", owner } });
				}
				return true;
			}
			return true;
		}

		if (auto* ui = RE::UI::GetSingleton(); ui) {
			const bool inConsole = ui->IsMenuOpen(RE::Console::MENU_NAME);
			const bool inMain = ui->IsMenuOpen(RE::MainMenu::MENU_NAME);
			const bool inApp = ui->IsApplicationMenuOpen();
			const bool inItem = ui->IsItemMenuOpen();
			const bool inModal = ui->IsModalMenuOpen();
			if (a_vk == VK_ESCAPE && !inConsole && Engine::Question::Cancel()) return true;
			if (inConsole || inMain || inApp || inItem || inModal) {
				if (IsRegisteredHotkey(a_vk, a_effective.shift, a_effective.ctrl, a_effective.alt) &&
					ShouldLogDiagnosticNow(lastDiagLogTickMs_)) {
					logger::info(
						"[UI::ControlCenter] Registered hotkey {} blocked by open menu (console={}, main={}, app={}, item={}, modal={}).",
						FormatCombo(a_vk, a_effective.shift, a_effective.ctrl, a_effective.alt),
						inConsole,
						inMain,
						inApp,
						inItem,
						inModal);
				}
				return false;
			}
		}

		if (isChatKey && draw_.load(std::memory_order_acquire) && AgentChat::Available()) {
			AgentChat::SetOpen(true);
			return true;
		}
		if (isTalkKey && draw_.load(std::memory_order_acquire) && VoiceInput::Begin()) return true;

		const bool isRegistered = IsRegisteredHotkey(a_vk, a_effective.shift, a_effective.ctrl, a_effective.alt);
		const bool isModifiedFuncKey = (a_vk >= VK_F1 && a_vk <= VK_F12 &&
			(a_effective.shift || a_effective.ctrl || a_effective.alt));
		if (isRegistered || isModifiedFuncKey) {
			if (isRegistered) {
				logger::info(
					"[UI::ControlCenter] Triggered Python hotkey: {} (src={})",
					FormatCombo(a_vk, a_effective.shift, a_effective.ctrl, a_effective.alt),
					InputSourceName(a_source));
			}
			Engine::EventBridge::GetSingleton()->EmitSyntheticEvent(
				"key_down",
				"input",
				nlohmann::json{
					{ "vk", a_vk },
					{ "scan_code", a_scanCode },
					{ "key", VkToKeyName(a_vk) },
					{ "shift", a_effective.shift },
					{ "ctrl", a_effective.ctrl },
					{ "alt", a_effective.alt }
				});
			return isRegistered;
		}

		if (watched && ShouldLogDiagnosticNow(lastDiagLogTickMs_)) {
			logger::info(
				"[UI::ControlCenter] Watched key {} (scan=0x{:X}, vk=0x{:X}, src={}) ignored: effective(S={},C={},A={}), di_avail={} di(S={},C={},A={}), win(S={},C={},A={}), toggle={}.",
				VkToKeyName(a_vk),
				a_scanCode,
				a_vk,
				InputSourceName(a_source),
				a_effective.shift,
				a_effective.ctrl,
				a_effective.alt,
				a_diAvailable,
				a_diMods.shift,
				a_diMods.ctrl,
				a_diMods.alt,
				a_winMods.shift,
				a_winMods.ctrl,
				a_winMods.alt,
				FormatCombo(cfg.uiToggleVk, cfg.uiToggleShift, cfg.uiToggleCtrl, cfg.uiToggleAlt));
		}

		return false;
	}

	void ControlCenter::LockGameControls(bool a_lock)
	{
		auto* cm = RE::ControlMap::GetSingleton();
		if (!cm) return;

		using UEFlag = RE::UserEvents::USER_EVENT_FLAG;
		constexpr std::uint32_t kBlockMask =
			static_cast<std::uint32_t>(UEFlag::kMovement) |
			static_cast<std::uint32_t>(UEFlag::kLooking) |
			static_cast<std::uint32_t>(UEFlag::kActivate) |
			static_cast<std::uint32_t>(UEFlag::kMenu) |
			static_cast<std::uint32_t>(UEFlag::kConsole) |
			static_cast<std::uint32_t>(UEFlag::kPOVSwitch) |
			static_cast<std::uint32_t>(UEFlag::kFighting) |
			static_cast<std::uint32_t>(UEFlag::kSneaking) |
			static_cast<std::uint32_t>(UEFlag::kMainFour) |
			static_cast<std::uint32_t>(UEFlag::kWheelZoom) |
			static_cast<std::uint32_t>(UEFlag::kJumping);

		if (a_lock) {
			const auto enabled = cm->GetRuntimeData().enabledControls.underlying();
			const auto toDisable = enabled & kBlockMask;
			if (toDisable != 0) {
				cm->ToggleControls(static_cast<UEFlag>(toDisable), false, true);
				disabledControlFlags_ |= toDisable;
			}
		} else if (disabledControlFlags_ != 0) {
			cm->ToggleControls(static_cast<UEFlag>(disabledControlFlags_), true, true);
			disabledControlFlags_ = 0;
		}
	}

	void ControlCenter::AttachWindowHook()
	{
		if (hwnd_ && origWndProc_) return;
		auto* data = RE::BSGraphics::Renderer::GetRendererDataSingleton();
		if (!data) return;

		hwnd_ = reinterpret_cast<HWND>(data->renderWindows[0].hWnd);
		if (hwnd_ && !origWndProc_) {
			origWndProc_ = reinterpret_cast<WNDPROC>(
				::SetWindowLongPtrW(hwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(WndProcHook)));
			if (origWndProc_ && !wndProcAttachedLogged_.exchange(true, std::memory_order_acq_rel)) {
				logger::info(
					"[UI::ControlCenter] Attached WndProcHook to hwnd=0x{:X} (orig=0x{:X}).",
					reinterpret_cast<std::uintptr_t>(hwnd_),
					reinterpret_cast<std::uintptr_t>(origWndProc_));
			}
		}
	}

	void ControlCenter::RaiseWindowHook(bool a_up)
	{
		if (!hwnd_ || !origWndProc_) return;
		const auto top = reinterpret_cast<WNDPROC>(::GetWindowLongPtrW(hwnd_, GWLP_WNDPROC));
		if (a_up) {
			if (top == WndProcHook) return;
			aboveWndProc_.store(top, std::memory_order_release);
			::SetWindowLongPtrW(hwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(WndProcHook));
		} else if (const auto above = aboveWndProc_.load(std::memory_order_acquire); above && top == WndProcHook) {
			::SetWindowLongPtrW(hwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(above));
			aboveWndProc_.store(nullptr, std::memory_order_release);
		}
	}

	void ControlCenter::TellMouseOver()
	{
		constexpr auto kProperty = L"SPF_MouseOverWindow";
		if (!hwnd_ || mouseOver_ == toldMouseOver_) return;
		if (mouseOver_) {
			toldMouseOver_ = ::SetPropW(hwnd_, kProperty, reinterpret_cast<HANDLE>(1)) != FALSE;
		} else {
			::RemovePropW(hwnd_, kProperty);
			toldMouseOver_ = false;
		}
	}

	void ControlCenter::ApplyScale()
	{
		const float scale = std::clamp(Core::ConfigManager::GetSingleton()->Get().uiScale, 0.6f, 2.5f);
		if (scale == appliedScale_) return;
		appliedScale_ = scale;
		auto&       style = ImGui::GetStyle();
		const float base = style.FontSizeBase;
		style = ImGuiStyle();
		ImGui::StyleColorsDark();
		ApplyDarkOrangeTheme(style);
		const ImGuiStyle plain = style;
		style.ScaleAllSizes(scale);
		// It rounds down, so below 100 % everything one pixel thick would vanish: borders, the text caret,
		// the cross of the window, and the mouse pointer itself.
		for (const auto line : { &ImGuiStyle::MouseCursorScale, &ImGuiStyle::_MainScale, &ImGuiStyle::WindowBorderSize, &ImGuiStyle::ChildBorderSize,
				 &ImGuiStyle::PopupBorderSize, &ImGuiStyle::FrameBorderSize, &ImGuiStyle::ImageBorderSize, &ImGuiStyle::TabBorderSize,
				 &ImGuiStyle::TabBarBorderSize, &ImGuiStyle::TabBarOverlineSize, &ImGuiStyle::TreeLinesSize, &ImGuiStyle::DragDropTargetBorderSize,
				 &ImGuiStyle::InputTextCursorSize, &ImGuiStyle::SeparatorSize, &ImGuiStyle::SeparatorTextBorderSize }) {
			style.*line = std::max(style.*line, plain.*line);
		}
		style.FontSizeBase = base;
		style.FontScaleMain = scale;
	}

	bool ControlCenter::InitImGui()
	{
		if (imguiInitialized_.load(std::memory_order_acquire)) return true;
		if (imguiInitFailed_) return false;

		auto* data = RE::BSGraphics::Renderer::GetRendererDataSingleton();
		if (!data) return false;

		device_ = reinterpret_cast<ID3D11Device*>(data->forwarder);
		context_ = reinterpret_cast<ID3D11DeviceContext*>(data->context);
		hwnd_ = reinterpret_cast<HWND>(data->renderWindows[0].hWnd);
		if (!device_ || !context_ || !hwnd_ || !::IsWindow(hwnd_)) return false;

		AttachWindowHook();

		IMGUI_CHECKVERSION();
		imguiContext_ = ImGui::CreateContext();
		ScopedContext ctx(imguiContext_);

		ImGuiIO& io = ImGui::GetIO();
		io.IniFilename = nullptr;
		io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;

		std::error_code ec;
		constexpr const char* kFontPath = "C:\\Windows\\Fonts\\segoeui.ttf";
		if (std::filesystem::exists(kFontPath, ec)) {
			static constexpr ImWchar kRanges[] = {
				0x0020, 0x00FF,
				0x0400, 0x052F,
				0
			};
			io.Fonts->AddFontFromFileTTF(kFontPath, 18.0f, nullptr, kRanges);
			constexpr const char* kMonoPath = "C:/Windows/Fonts/consola.ttf";
			if (std::filesystem::exists(kMonoPath, ec)) {
				monoFont_ = io.Fonts->AddFontFromFileTTF(kMonoPath, 16.0f, nullptr, kRanges);
			}
		} else {
			io.Fonts->AddFontDefault();
		}

		ImGui::StyleColorsDark();
		ApplyScale();

		const bool win32Ok = ImGui_ImplWin32_Init(hwnd_);
		if (!win32Ok || !ImGui_ImplDX11_Init(device_, context_)) {
			// Do not leak a context per frame and do not retry forever: disable the overlay.
			logger::error("[UI::ControlCenter] ImGui Win32/DX11 backend init failed; overlay disabled.");
			if (win32Ok) ImGui_ImplWin32_Shutdown();
			ImGui::DestroyContext(imguiContext_);
			imguiContext_ = nullptr;
			monoFont_ = nullptr;
			imguiInitFailed_ = true;
			return false;
		}

		imguiInitialized_.store(true, std::memory_order_release);
		logger::info("[UI::ControlCenter] Initialized ImGui DX11 overlay.");
		return true;
	}

	void ControlCenter::RenderOverlay(
		bool a_controlOpen,
		bool a_interactive,
		bool a_inMainMenu,
		bool a_inMenu,
		bool a_gamePaused)
	{
		if (!imguiInitialized_.load(std::memory_order_acquire) || !context_) return;

		auto* data = RE::BSGraphics::Renderer::GetRendererDataSingleton();
		if (!data) return;

		struct ComTargetsGuard
		{
			ID3D11RenderTargetView* rtv{ nullptr };
			ID3D11DepthStencilView* dsv{ nullptr };
			~ComTargetsGuard()
			{
				if (rtv) rtv->Release();
				if (dsv) dsv->Release();
			}
		} targets;

		context_->OMGetRenderTargets(1, &targets.rtv, &targets.dsv);
		auto* fallbackRTV = targets.rtv
			? nullptr
			: reinterpret_cast<ID3D11RenderTargetView*>(data->renderWindows[0].renderView);
		auto* activeRTV = targets.rtv ? targets.rtv : fallbackRTV;
		if (!activeRTV) return;

		if (activeRTV != cachedRtvPtr_ || cachedRtvW_ == 0 || cachedRtvH_ == 0) {
			ID3D11Resource* resource = nullptr;
			activeRTV->GetResource(&resource);
			if (resource) {
				ID3D11Texture2D* tex = nullptr;
				if (SUCCEEDED(resource->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&tex))) && tex) {
					D3D11_TEXTURE2D_DESC desc{};
					tex->GetDesc(&desc);
					if (desc.Width > 0 && desc.Height > 0) {
						cachedRtvPtr_ = activeRTV;
						cachedRtvW_ = desc.Width;
						cachedRtvH_ = desc.Height;
					}
					tex->Release();
				}
				resource->Release();
			}
		}

		const UINT width = cachedRtvW_ ? cachedRtvW_ : static_cast<UINT>(data->renderWindows[0].windowWidth);
		const UINT height = cachedRtvH_ ? cachedRtvH_ : static_cast<UINT>(data->renderWindows[0].windowHeight);
		if (width == 0 || height == 0) return;

		{
			ScopedContext ctx(imguiContext_);
			ImGuiIO&      io = ImGui::GetIO();
			const bool    hasFocus = (::GetForegroundWindow() == hwnd_);
			io.MouseDrawCursor = a_interactive;

			ImGui_ImplDX11_NewFrame();
			ImGui_ImplWin32_NewFrame();
			io.DisplaySize = ImVec2(static_cast<float>(width), static_cast<float>(height));

			if (a_interactive && hasFocus) {
				POINT cursor{};
				RECT  client{};
				if (::GetCursorPos(&cursor) && ::ScreenToClient(hwnd_, &cursor) && ::GetClientRect(hwnd_, &client)) {
					const float cw = static_cast<float>(client.right - client.left);
					const float ch = static_cast<float>(client.bottom - client.top);
					if (cw > 0.0f && ch > 0.0f) {
						io.AddMousePosEvent(
							static_cast<float>(cursor.x) * (static_cast<float>(width) / cw),
							static_cast<float>(cursor.y) * (static_cast<float>(height) / ch));
					}
				}
				const bool swapped = ::GetSystemMetrics(SM_SWAPBUTTON) != 0;
				io.AddMouseButtonEvent(0, (::GetAsyncKeyState(swapped ? VK_RBUTTON : VK_LBUTTON) & 0x8000) != 0);
				io.AddMouseButtonEvent(1, (::GetAsyncKeyState(swapped ? VK_LBUTTON : VK_RBUTTON) & 0x8000) != 0);
				io.AddMouseButtonEvent(2, (::GetAsyncKeyState(VK_MBUTTON) & 0x8000) != 0);

				const float wheel = pendingWheel_.exchange(0.0f, std::memory_order_relaxed);
				if (wheel != 0.0f) io.AddMouseWheelEvent(0.0f, wheel);
			}

			Localization::Get().BeginFrame();
			ApplyScale();
			ImGui::NewFrame();
			mouseOver_ = a_interactive && io.WantCaptureMouse;
			if (!a_inMainMenu && !a_inMenu) Engine::Highlight::DrawFrames();

			DrawHudSurfaces(static_cast<float>(width), static_cast<float>(height), a_inMainMenu || a_inMenu, a_gamePaused);
			DrawStandaloneWindows();
			if (AgentChat::IsOpen()) AgentChat::Draw();
			if (VoiceInput::Visible()) VoiceInput::Draw();

			if (a_controlOpen) {
				ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.45f), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
				ImGui::SetNextWindowSize(ImVec2(std::min(Style::Em(60.0f), io.DisplaySize.x * 0.9f), std::min(Style::Em(38.0f), io.DisplaySize.y * 0.85f)), ImGuiCond_FirstUseEver);
				static const auto kept = Core::ConfigManager::GetSingleton()->GetUiSetting("window");
				if (kept.is_array() && kept.size() == 4) {  // where the player left it
					const auto size = ImVec2(kept[2].get<float>(), kept[3].get<float>());
					const auto pos = ImVec2(std::clamp(kept[0].get<float>(), 0.0f, std::max(0.0f, io.DisplaySize.x - Style::Em(10.0f))), std::clamp(kept[1].get<float>(), 0.0f, std::max(0.0f, io.DisplaySize.y - Style::Em(4.0f))));
					ImGui::SetNextWindowPos(pos, ImGuiCond_FirstUseEver);
					ImGui::SetNextWindowSize(size, ImGuiCond_FirstUseEver);
				}
				ImGui::SetNextWindowSizeConstraints(ImVec2(Style::Em(38.0f), Style::Em(20.0f)), io.DisplaySize);
				bool openFlag = IsOpen();
				const auto& uiCfg = Core::ConfigManager::GetSingleton()->Get();
				const auto  title = std::format("The Elder Python Scrolls ({})###SPFControlCenter",
					 FormatCombo(uiCfg.uiToggleVk, uiCfg.uiToggleShift, uiCfg.uiToggleCtrl, uiCfg.uiToggleAlt));
				static float menuLeft = 0.0f, menuTop = 0.0f, menuRight = 0.0f, menuBottom = 0.0f;
				if (ImGui::Begin(title.c_str(), &openFlag)) {
					menuLeft = ImGui::GetWindowPos().x;
					menuTop = ImGui::GetWindowPos().y;
					menuRight = menuLeft + ImGui::GetWindowWidth();
					menuBottom = menuTop + ImGui::GetWindowHeight();
					static ImVec4 saved{};
					const ImVec4  now{ menuLeft, menuTop, menuRight - menuLeft, menuBottom - menuTop };
					if (saved.z == 0.0f) saved = now;
					if (std::memcmp(&saved, &now, sizeof(now)) != 0 && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
						saved = now;
						Core::ConfigManager::GetSingleton()->SetUiSetting("window", { now.x, now.y, now.z, now.w });
					}
					DrawTrouble();
					if (ImGui::BeginTabBar("SPFTabs")) {
						std::string wanted;
						{
							std::scoped_lock lk(tabMutex_);
							wanted = std::exchange(wantedTab_, {});
							if (std::ranges::any_of(kDeveloperTabs, [&](const TabEntry& t) { return t.id == wanted; })) {
								wantedInner_ = std::exchange(wanted, "developer");
							}
						}
						for (const auto& [id, label, tab] : kTabs) {
							if (!ImGui::BeginTabItem(T(label), nullptr, wanted == id ? ImGuiTabItemFlags_SetSelected : 0)) continue;
							if (tab != MenuTab::kDeveloper) {
								std::scoped_lock lk(tabMutex_);
								tab_ = id;
							}
							DrawTab(tab);
							ImGui::EndTabItem();
						}
						ImGui::EndTabBar();
					}
				}
				ImGui::End();
				if (!openFlag) {
					SetOpen(false);
				}
				ScriptEditor::Get().Draw(monoFont_);
				if (moduleLogOpen_) {
					// Beside the menu or below it, where there is room; else over its lower part
					const float side = io.DisplaySize.x - menuRight - 16.0f, under = io.DisplaySize.y - menuBottom - 16.0f;
					ImVec2      pos(menuLeft + Style::Em(4.0f), menuTop + (menuBottom - menuTop) * 0.45f);
					ImVec2      size(menuRight - menuLeft - Style::Em(8.0f), (menuBottom - menuTop) * 0.52f);
					if (side > Style::Em(20.0f)) {
						pos = ImVec2(menuRight + 8.0f, menuTop);
						size = ImVec2(std::min(side, Style::Em(42.0f)), menuBottom - menuTop);
					} else if (under > Style::Em(12.0f)) {
						pos = ImVec2(menuLeft, menuBottom + 8.0f);
						size = ImVec2(menuRight - menuLeft, under);
					}
					ImGui::SetNextWindowPos(pos, ImGuiCond_Appearing);
					ImGui::SetNextWindowSize(size, ImGuiCond_Appearing);
					const auto logTitle = std::format("{}: {}###SPFModuleLog", T("Log"), moduleLogModule_.empty() ? "-" : Runtime::RuntimeTelemetry::GetSingleton()->NameOfModule(moduleLogModule_));
					if (ImGui::Begin(logTitle.c_str(), &moduleLogOpen_)) {
						DrawModuleLogBody();
					}
					ImGui::End();
				}
			}
			textInputActive_.store(ImGui::GetIO().WantTextInput, std::memory_order_relaxed);

			ImGui::Render();

			const auto* drawData = ImGui::GetDrawData();
			if (drawData && drawData->TotalVtxCount > 0) {
				bool usedFallback = false;
				if (!targets.rtv && fallbackRTV) {
					usedFallback = true;
					context_->OMSetRenderTargets(1, &fallbackRTV, nullptr);
				}

				ImGui_ImplDX11_RenderDrawData(const_cast<ImDrawData*>(drawData));

				if (usedFallback) {
					context_->OMSetRenderTargets(0, nullptr, nullptr);
				}
			}
		}
	}

	void ControlCenter::DrawTabInMenuFramework(MenuTab a_tab)
	{
		G::ScopedFramework fw;
		if (IsOpen()) {  // both menus hear the mouse: a click in our window must not press what is under it
			G::TextWrapped("%s", T("The separate window is open. Close it to go on here."));
			return;
		}
		if (a_tab == MenuTab::kScripts && logInFramework_) {
			if (G::Button(T("Back"))) logInFramework_ = false;
			G::Spacing();
			DrawModuleLogBody();
			return;
		}
		DrawTab(a_tab);
	}

	void ControlCenter::ShowTab(std::string a_tab, std::string a_script)
	{
		std::scoped_lock lk(tabMutex_);
		if (!a_tab.empty()) wantedTab_ = std::move(a_tab);
		if (!a_script.empty()) wantedScript_ = std::move(a_script);
	}

	std::string ControlCenter::CurrentTab() const
	{
		std::scoped_lock lk(tabMutex_);
		return tab_;
	}

	void ControlCenter::DrawTab(MenuTab a_tab)
	{
		switch (a_tab) {
		case MenuTab::kScripts: DrawScriptsTab(); break;
		case MenuTab::kAgent: AgentTab::Draw(); break;
		case MenuTab::kSettings: DrawSettingsTab(); break;
		case MenuTab::kDeveloper: DrawDeveloperTab(); break;
		case MenuTab::kOverview: DrawOverviewTab(); break;
		case MenuTab::kPerformance: DrawPerformanceTab(); break;
		case MenuTab::kEvents: DrawEventsTab(); break;
		case MenuTab::kDiagnostics: DrawDiagnosticsTab(); break;
		case MenuTab::kInspector: DrawInspectorTab(); break;
		case MenuTab::kPapyrus: DrawPapyrusTab(); break;
		case MenuTab::kModuleLog: DrawModuleLogBody(); break;
		}
	}

	/// At the right end of the tabs: whether everything works.
	void ControlCenter::DrawTrouble()
	{
		auto        trouble = Trouble();
		const bool  fine = trouble.empty();
		const auto  bar = ImGui::GetCursorPos();
		const float right = ImGui::GetWindowContentRegionMax().x;
		if (fine) trouble = T("Everything works");
		const float dot = Style::Em(0.9f);
		const float room = right - bar.x - Style::Em(26.0f);  // what the tabs leave
		const float width = std::min(ImGui::CalcTextSize(trouble.c_str()).x, std::max(room, 0.0f));
		ImGui::SetCursorPos(ImVec2(right - width - dot, bar.y + ImGui::GetStyle().FramePadding.y));
		const auto  at = ImGui::GetCursorScreenPos();
		const float line = ImGui::GetTextLineHeight();
		const auto  color = ImGui::GetColorU32(fine ? Style::kGood : Style::kBad);
		if (ImGui::InvisibleButton("##state", ImVec2(width + dot, line)) && !fine) ShowTrouble();
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", trouble.c_str());
		auto* draw = ImGui::GetWindowDrawList();
		draw->AddCircleFilled(ImVec2(at.x + line * 0.25f, at.y + line * 0.55f), line * 0.2f, color);
		draw->PushClipRect(at, ImVec2(at.x + width + dot, at.y + line), true);
		draw->AddText(ImVec2(at.x + dot, at.y), color, trouble.c_str());
		draw->PopClipRect();
		ImGui::SetCursorPos(bar);
	}

	void ControlCenter::DrawDeveloperTab()
	{
		if (!G::BeginTabBar("SPFDeveloperTabs")) return;
		std::string wanted;
		{
			std::scoped_lock lk(tabMutex_);
			wanted = std::exchange(wantedInner_, {});
		}
		for (const auto& [id, label, tab] : kDeveloperTabs) {
			if (!G::BeginTabItem(T(label), nullptr, wanted == id ? ImGuiTabItemFlags_SetSelected : 0)) continue;
			{
				std::scoped_lock lk(tabMutex_);
				tab_ = id;
			}
			G::Spacing();
			DrawTab(tab);
			G::EndTabItem();
		}
		G::EndTabBar();
	}

	void ControlCenter::DrawOverviewTab()
	{
		const bool  ready = Runtime::PythonRuntime::GetSingleton()->IsReady();
		const auto  perf = Core::Diagnostics::GetSingleton()->GetPerfSnapshot();
		const auto* sm = Core::SessionManager::GetSingleton();
		const auto  rules = Engine::CombatRuleEngine::GetSingleton()->ListRules();
		const auto  plugins = Runtime::PluginRegistry::GetSingleton()->ListPlugins();
		const auto  probes = Runtime::PluginRegistry::GetSingleton()->ProbeOptionalSkyrimPlugins();

		G::Text(T("SPF Version: %s"), SPF_VERSION_STRING);
		G::SameLine();
		G::TextColored(
			ready ? ImVec4(0.3f, 0.9f, 0.4f, 1.0f) : ImVec4(0.95f, 0.55f, 0.2f, 1.0f),
			"%s", ready ? T("Python works") : T("Python is starting or disabled"));
		G::Text(T("Session Generation: %llu | In-Game: %s"), sm->Generation(), sm->IsInGame() ? T("Yes") : T("No"));
		G::Separator();

		if (G::Button(T("Reload All Scripts"))) {
			Runtime::PythonRuntime::GetSingleton()->RequestReloadAll();
		}
		G::SameLine();
		if (G::Button(T("Save Global Storage"))) {
			Persistence::StorageEngine::GetSingleton()->SaveGlobalToDisk();
		}
		G::SameLine();
		if (G::Button(T("Emit Test Event"))) {
			Engine::EventBridge::GetSingleton()->EmitSyntheticEvent("spf_ui_ping", "ui", nlohmann::json{ { "ping", true } });
		}

		G::Separator();
		G::Text(T("Events Received: %llu (Dropped: %llu, Queue: %zu)"),
			perf.eventsReceived, perf.eventsDropped, Engine::EventBridge::GetSingleton()->QueueDepth());
		G::Text(T("Game Thread Tasks: %llu/%llu (Dropped: %llu, Queue: %zu)"),
			perf.tasksExecuted, perf.tasksQueued, perf.tasksDropped, Engine::GameThreadDispatcher::GetSingleton()->QueueDepth());
		G::Text(T("Sync Queries: %llu (Timeouts: %llu)"), perf.syncQueries, perf.syncQueryTimeouts);
		G::Text(T("Game Thread Drain Us (Last / Max): %llu / %llu"), perf.lastGameThreadDrainUs, perf.maxGameThreadDrainUs);
		G::Text(T("Hot Reloads: %llu | Python Errors: %llu"), perf.reloadCount, perf.pythonErrors);
		G::Text(T("Active Pre-Damage Combat Rules: %zu | Registered Native Plugins: %zu"), rules.size(), plugins.size());

		G::Separator();
		G::TextUnformatted(T("Optional Skyrim Plugins:"));
		for (const auto& probe : probes) {
			G::BulletText("%s (%s): %s", probe.name.c_str(), probe.dllName.c_str(), probe.loaded ? T("Loaded") : T("Not loaded"));
		}
	}

	namespace
	{
		bool ContainsCaseInsensitive(std::string_view a_hay, std::string_view a_needle)
		{
			if (a_needle.empty()) return true;
			const auto it = std::search(a_hay.begin(), a_hay.end(), a_needle.begin(), a_needle.end(),
				[](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); });
			return it != a_hay.end();
		}
	}

	void ControlCenter::DrawEventsTab()
	{
		G::SetNextItemWidth(Style::Em(22.0f));
		G::InputText(T("Event Name"), syntheticNameBuf_, sizeof(syntheticNameBuf_));
		G::SetNextItemWidth(Style::Em(22.0f));
		G::InputText(T("Payload JSON"), syntheticJsonBuf_, sizeof(syntheticJsonBuf_));
		if (G::Button(T("Emit Synthetic Event"))) {
			nlohmann::json payload = nlohmann::json::object();
			bool           valid = true;
			try {
				payload = nlohmann::json::parse(syntheticJsonBuf_);
			} catch (...) {
				valid = false;
			}
			if (valid) {
				Engine::EventBridge::GetSingleton()->EmitSyntheticEvent(syntheticNameBuf_, "ui", std::move(payload));
			} else {
				Core::Diagnostics::GetSingleton()->Record("warn", "UI", "Synthetic event not sent: payload is not valid JSON.");
			}
		}

		G::Separator();
		G::SetNextItemWidth(260.0f);
		G::InputTextWithHint("##evfilter", T("filter (name / source / payload)"), eventsFilterBuf_, sizeof(eventsFilterBuf_));
		G::SameLine();
		if (G::Checkbox(T("Pause"), &eventsPaused_) && eventsPaused_) {
			eventsFrozen_ = Runtime::RuntimeTelemetry::GetSingleton()->RecentEvents(256);
		}
		decltype(eventsFrozen_) liveEvents;
		if (!eventsPaused_) {
			liveEvents = Runtime::RuntimeTelemetry::GetSingleton()->RecentEvents(256);
		}
		const auto& events = eventsPaused_ ? eventsFrozen_ : liveEvents;
		const std::string_view filter(eventsFilterBuf_);
		std::size_t shown = 0;
		if (G::BeginChild("SPFEventsScroll", ImVec2(0, 0), true)) {
			for (const auto& ev : events) {
				if (!ContainsCaseInsensitive(ev.name, filter) && !ContainsCaseInsensitive(ev.source, filter) &&
					!ContainsCaseInsensitive(ev.payloadPreview, filter)) {
					continue;
				}
				++shown;
				G::TextColored(ImVec4(0.55f, 0.8f, 1.0f, 1.0f), "%s", ev.name.c_str());
				G::SameLine();
				G::TextDisabled(T("[%s, gen %llu]"), ev.source.c_str(), ev.sessionGen);
				G::SameLine();
				G::TextUnformatted(ev.payloadPreview.c_str());
			}
			if (shown == 0) G::TextDisabled(T("No events match."));
		}
		G::EndChild();
	}

	void ControlCenter::OpenModuleLog(const std::string& a_module)
	{
		if (moduleLogModule_ != a_module) {
			moduleLogModule_ = a_module;
			moduleLogPaused_ = false;
			moduleLogFrozen_.clear();
			moduleLogFollow_ = true;
		}
		(G::InFramework() ? logInFramework_ : moduleLogOpen_) = true;
	}

	void ControlCenter::DrawModuleLogBody()
	{
		auto*      tel = Runtime::RuntimeTelemetry::GetSingleton();
		const auto mods = tel->GetModules();
		auto       ids = tel->ModulesWithLog();
		for (const auto& m : mods) {
			if (std::find(ids.begin(), ids.end(), m.id) == ids.end()) ids.push_back(m.id);
		}
		std::sort(ids.begin(), ids.end());
		if (moduleLogModule_.empty() && !ids.empty()) moduleLogModule_ = ids.front();

		G::SetNextItemWidth(Style::Em(13.0f));
		if (G::BeginCombo("##script", moduleLogModule_.empty() ? "-" : tel->NameOfModule(moduleLogModule_).c_str())) {
			for (const auto& id : ids) {
				const bool loaded = std::any_of(mods.begin(), mods.end(), [&](const auto& m) { return m.id == id && m.active; });
				const auto label = (loaded ? tel->NameOfModule(id) : tel->NameOfModule(id) + "  (" + T("not running") + ")") + "###" + id;
				if (G::Selectable(label.c_str(), id == moduleLogModule_)) {
					OpenModuleLog(id);
				}
			}
			G::EndCombo();
		}
		Style::Flow(Style::Em(11.0f));
		G::SetNextItemWidth(Style::Em(11.0f));
		G::InputTextWithHint("##mlfilter", T("filter text"), moduleLogFilter_, sizeof(moduleLogFilter_));
		Style::Flow(Style::BoxWidth(T("Pause")));
		if (G::Checkbox(T("Pause"), &moduleLogPaused_) && moduleLogPaused_) {
			moduleLogFrozen_ = tel->GetModuleLog(moduleLogModule_);
		}
		Style::Flow(Style::BoxWidth(T("Follow")));
		G::Checkbox(T("Follow"), &moduleLogFollow_);
		Style::Flow(Style::BoxWidth(T("Clear")));
		if (G::Button(T("Clear"))) {
			tel->ClearModuleLog(moduleLogModule_);
			moduleLogFrozen_.clear();
		}

		static constexpr const char* kKinds[5] = { "info", "warn", "error", "event", "system" };
		static const ImVec4          kColors[5] = {
            ImVec4(0.85f, 0.85f, 0.85f, 1.0f), ImVec4(0.95f, 0.8f, 0.3f, 1.0f), ImVec4(0.95f, 0.4f, 0.4f, 1.0f),
            ImVec4(0.55f, 0.8f, 1.0f, 1.0f), ImVec4(0.6f, 0.9f, 0.6f, 1.0f)
		};
		const char* kindLabels[5] = { T("Log"), T("Warnings"), T("Errors"), T("Events"), T("Framework") };
		for (int k = 0; k < 5; ++k) {
			if (k > 0) Style::Flow(Style::BoxWidth(kindLabels[k]));
			G::PushStyleColor(ImGuiCol_Text, kColors[k]);
			G::Checkbox(kindLabels[k], &moduleLogShow_[k]);
			G::PopStyleColor();
		}

		std::vector<Runtime::ModuleLogEntry> live;
		if (!moduleLogPaused_) live = tel->GetModuleLog(moduleLogModule_);
		const auto&            lines = moduleLogPaused_ ? moduleLogFrozen_ : live;
		const std::string_view filter(moduleLogFilter_);

		Style::Flow(Style::BoxWidth(T("Copy")));
		if (G::Button(T("Copy"))) {
			std::string all;
			for (const auto& e : lines) all += std::format("{} [{}] {}\n", e.time, e.kind, e.text);
			G::SetClipboardText(all.c_str());
		}

		std::size_t shown = 0;
		if (G::BeginChild("SPFModuleLogScroll", ImVec2(0, 0), true)) {
			const bool atBottom = G::GetScrollY() >= G::GetScrollMaxY() - 4.0f;
			for (const auto& e : lines) {
				int k = 0;
				while (k < 5 && e.kind != kKinds[k]) ++k;
				if (k == 5) k = 0;  // debug and unknown kinds count as log
				if (!moduleLogShow_[k]) continue;
				if (!filter.empty() && !ContainsCaseInsensitive(e.text, filter)) continue;
				++shown;
				G::TextDisabled("%s", e.time.c_str());
				G::SameLine();
				G::PushStyleColor(ImGuiCol_Text, kColors[k]);
				G::TextWrapped("%s", e.text.c_str());
				G::PopStyleColor();
			}
			if (shown == 0) {
				G::TextDisabled("%s", moduleLogModule_.empty() ? T("No modules.") : T("Nothing logged yet: lines appear as the module logs, receives events or fails."));
			}
			const std::uint64_t lastSeq = lines.empty() ? 0 : lines.back().seq;
			if (moduleLogFollow_ && lastSeq != moduleLogLastSeq_ && atBottom) {
				G::SetScrollHereY(1.0f);
			}
			moduleLogLastSeq_ = lastSeq;
		}
		G::EndChild();
	}

	void ControlCenter::RequestDescribe(std::string a_script)
	{
		// Describing may load a .pex from disk/BSA; never do that inside the render hook.
		{
			std::scoped_lock lk(describeMutex_);
			describeInFlight_ = true;
		}
		const bool posted = Engine::GameThreadDispatcher::GetSingleton()->PostMutation(
			"UiDescribeScript",
			[this, name = std::move(a_script)]() {
				std::string json = "null";
				try {
					json = Papyrus::PapyrusBridge::DescribeScriptOnGameThread(name);
				} catch (const std::exception& e) {
					logger::warn("[UI] Describe '{}' failed: {}", name, e.what());
				}
				std::scoped_lock lk(describeMutex_);
				describeResult_ = std::move(json);
			},
			false);
		if (!posted) {
			std::scoped_lock lk(describeMutex_);
			describeInFlight_ = false;
		}
	}

	void ControlCenter::DrawDiagnosticsTab()
	{
		G::SetNextItemWidth(-90.0f);
		if (refocusEval_) {
			G::SetKeyboardFocusHere();  // focus the input drawn next (after Run / Enter)
			refocusEval_ = false;
		}
		const bool submitted = G::InputTextWithHint("##pyeval", T("Python (persistent namespace; e.g. spf.get_player())"),
			evalInputBuf_, sizeof(evalInputBuf_), ImGuiInputTextFlags_EnterReturnsTrue);
		G::SameLine();
		if ((G::Button(T("Run"), ImVec2(80.0f, 0.0f)) || submitted) && evalInputBuf_[0] != '\0') {
			Engine::EventBridge::GetSingleton()->EmitSyntheticEvent(
				"_spf_eval",
				"ui",
				nlohmann::json{ { "code", std::string(evalInputBuf_) } });
			evalInputBuf_[0] = '\0';
			refocusEval_ = true;
		}
		G::Checkbox(T("info"), &diagShowInfo_);
		G::SameLine();
		G::Checkbox(T("warn"), &diagShowWarn_);
		G::SameLine();
		G::Checkbox(T("error"), &diagShowError_);
		G::SameLine();
		G::SetNextItemWidth(220.0f);
		G::InputTextWithHint("##diagfilter", T("filter"), diagFilterBuf_, sizeof(diagFilterBuf_));
		G::SameLine();
		const bool copy = G::Button(T("Copy"));
		G::Separator();

		const auto       entries = Core::Diagnostics::GetSingleton()->Recent(300);
		std::string      clip;
		std::string_view filter(diagFilterBuf_);
		if (G::BeginChild("SPFDiagScroll", ImVec2(0, 0), true)) {
			for (const auto& entry : entries) {
				const bool isErr = entry.level == "error";
				const bool isWarn = entry.level == "warn";
				if ((isErr && !diagShowError_) || (isWarn && !diagShowWarn_) || (!isErr && !isWarn && !diagShowInfo_)) {
					continue;
				}
				if (!ContainsCaseInsensitive(entry.message, filter) && !ContainsCaseInsensitive(entry.category, filter)) {
					continue;
				}
				ImVec4 col(0.85f, 0.85f, 0.85f, 1.0f);
				if (isErr) col = ImVec4(0.95f, 0.35f, 0.35f, 1.0f);
				else if (isWarn) col = ImVec4(0.95f, 0.80f, 0.30f, 1.0f);
				else if (entry.category == "Repl") col = ImVec4(0.55f, 0.95f, 0.55f, 1.0f);
				G::PushStyleColor(ImGuiCol_Text, col);
				G::TextWrapped("[%s] [%s] %s", entry.level.c_str(), entry.category.c_str(), entry.message.c_str());
				G::PopStyleColor();
				if (copy) clip += std::format("[{}] [{}] {}\n", entry.level, entry.category, entry.message);
			}
		}
		G::EndChild();
		if (copy) G::SetClipboardText(clip.c_str());
	}

	void ControlCenter::DrawInspectorTab()
	{
		G::SetNextItemWidth(Style::Em(8.0f));
		G::InputText(T("Target FormID (hex)"), inspectorHexBuf_, sizeof(inspectorHexBuf_));
		G::SameLine();
		if (G::Button(T("Inspect Player (0x14)"))) {
			std::snprintf(inspectorHexBuf_, sizeof(inspectorHexBuf_), "0x14");
			Runtime::RuntimeTelemetry::GetSingleton()->RequestInspectorRefresh(0x14, 2048.0f);
		}
		G::SameLine();
		if (G::Button(T("Inspect FormID"))) {
			std::uint32_t    parsedId = 0x14;
			std::string_view sv(inspectorHexBuf_);
			if (sv.starts_with("0x") || sv.starts_with("0X")) sv.remove_prefix(2);
			std::from_chars(sv.data(), sv.data() + sv.size(), parsedId, 16);
			Runtime::RuntimeTelemetry::GetSingleton()->RequestInspectorRefresh(parsedId, 2048.0f);
		}

		const auto cache = Runtime::RuntimeTelemetry::GetSingleton()->GetInspectorSnapshot();
		G::TextUnformatted(cache.statusMessage.c_str());
		G::Separator();

		if (cache.world && cache.world->valid) {
			G::Text(T("Cell: '%s' (0x%08X) | Worldspace: '%s' | Hour: %.2f | Weather: %s"),
				cache.world->cellName.c_str(),
				cache.world->cellFormId,
				cache.world->worldspaceName.c_str(),
				cache.world->gameHour,
				cache.world->weatherEditorId.c_str());
		}
		if (cache.actor) {
			const auto& a = *cache.actor;
			G::Text(T("Actor '%s' (0x%08X) Lv %u | HP %.1f/%.1f | MP %.1f/%.1f | SP %.1f/%.1f | Gold %d"),
				a.name.c_str(), a.formId, a.level,
				a.health, a.maxHealth, a.magicka, a.maxMagicka, a.stamina, a.maxStamina, a.goldCount);
		}
		if (cache.actorExt && cache.actorExt->valid) {
			const auto& ext = *cache.actorExt;
			G::Text(T("Race: %s (%s) | Factions: %zu | Keywords: %zu | Active Effects: %zu"),
				ext.raceName.c_str(), ext.raceEditorId.c_str(),
				ext.factions.size(), ext.keywords.size(), ext.activeEffects.size());
		}

		G::Spacing();
		G::Text(T("Nearby References (%zu)"), cache.nearbyRefs.size());
		if (G::BeginChild("SPFNearbyScroll", ImVec2(0, 0), true)) {
			for (const auto& ref : cache.nearbyRefs) {
				G::Text(T("0x%08X | %-24s | %.0fu | %s"),
					ref.formId,
					ref.name.c_str(),
					ref.distance,
					ref.isActor ? T("Actor") : T("Object"));
			}
		}
		G::EndChild();
	}

	void ControlCenter::DrawPapyrusTab()
	{
		// NOTE: the overlay renders on Skyrim's main thread, so VM introspection is called directly
		// (never through GameThreadDispatcher::RunSyncQuery, which would wait on this same thread).
		G::TextWrapped(
			"%s", T("Inspect any Papyrus script loaded by the VM - vanilla, SKSE, or natives added by other plugins "
			"(PapyrusExtender, PapyrusUtil, JContainers...) - and call its functions. Python: spf.papyrus.script(name).Func(...)"));
		{
			std::scoped_lock lk(describeMutex_);
			if (describeResult_) {
				papyrusDescribeJson_ = std::move(*describeResult_);
				describeResult_.reset();
				describeInFlight_ = false;
			}
		}
		G::SetNextItemWidth(260.0f);
		const bool enter = G::InputText(T("Script"), papyrusScriptBuf_, sizeof(papyrusScriptBuf_), ImGuiInputTextFlags_EnterReturnsTrue);
		G::SameLine();
		if (G::Button(T("Describe")) || enter) {
			RequestDescribe(papyrusScriptBuf_);
			papyrusSelectedFn_.clear();
		}
		G::SameLine();
		if (describeInFlight_) {
			G::TextDisabled(T("loading..."));
		}
		G::SameLine();
		if (G::Button(T("List loaded scripts"))) {
			papyrusLoadedScripts_ = Papyrus::PapyrusBridge::ListLoadedScriptsOnGameThread();
		}

		if (G::CollapsingHeader(T("Known Papyrus extensions"))) {
			static constexpr std::array<std::pair<const char*, const char*>, 10> kKnown{ {
				{ "SKSE", "SKSE" },
				{ "PapyrusExtender (po3)", "PO3_SKSEFunctions" },
				{ "PapyrusUtil", "StorageUtil" },
				{ "PapyrusUtil JSON", "JsonUtil" },
				{ "JContainers", "JValue" },
				{ "ConsoleUtil", "ConsoleUtil" },
				{ "NiOverride", "NiOverride" },
				{ "MfgFix", "MfgConsoleFunc" },
				{ "UIExtensions", "UIExtensions" },
				{ "SPF Bridge", "SPF_Bridge" },
			} };
			for (const auto& [label, scriptName] : kKnown) {
				if (G::SmallButton(std::format("{} ({})", label, scriptName).c_str())) {
					std::snprintf(papyrusScriptBuf_, sizeof(papyrusScriptBuf_), "%s", scriptName);
					RequestDescribe(scriptName);
					papyrusSelectedFn_.clear();
				}
			}
		}

		if (!papyrusLoadedScripts_.empty() && G::CollapsingHeader(T("Loaded scripts"), ImGuiTreeNodeFlags_DefaultOpen)) {
			G::SetNextItemWidth(260.0f);
			G::InputTextWithHint("##scriptfilter", T("filter"), papyrusFilterBuf_, sizeof(papyrusFilterBuf_));
			if (G::BeginChild("SPFPapyrusScripts", ImVec2(0, 140.0f), true)) {
				for (const auto& name : papyrusLoadedScripts_) {
					if (!ContainsCaseInsensitive(name, papyrusFilterBuf_)) continue;
					if (G::Selectable(name.c_str())) {
						std::snprintf(papyrusScriptBuf_, sizeof(papyrusScriptBuf_), "%s", name.c_str());
						RequestDescribe(name);
						papyrusSelectedFn_.clear();
					}
				}
			}
			G::EndChild();
		}

		G::Separator();
		if (papyrusDescribeJson_.empty()) {
			G::TextDisabled(T("Describe a script to see its functions."));
			return;
		}
		nlohmann::json desc;
		try {
			desc = nlohmann::json::parse(papyrusDescribeJson_);
		} catch (...) {
		}
		if (!desc.is_object()) {
			G::TextColored(ImVec4(0.95f, 0.5f, 0.3f, 1.0f), T("Script '%s' is not available in the VM (not installed?)."), papyrusScriptBuf_);
			return;
		}

		const auto fmtFn = [](const nlohmann::json& a_fn) {
			std::string sig = std::format("{} {}(", a_fn.value("return_type", "None"), a_fn.value("name", "?"));
			bool first = true;
			for (const auto& p : a_fn.value("params", nlohmann::json::array())) {
				sig += std::format("{}{} {}", first ? "" : ", ", p.value("type", "?"), p.value("name", "?"));
				first = false;
			}
			sig += ")";
			if (a_fn.value("is_native", false)) sig += " native";
			return sig;
		};

		G::Text(T("%s extends %s"), desc.value("name", "?").c_str(),
			desc["parent"].is_string() ? desc["parent"].get<std::string>().c_str() : "(none)");
		if (G::BeginChild("SPFPapyrusFns", ImVec2(0, 220.0f), true)) {
			for (const auto& [key, isGlobal] : { std::pair{ "global_functions", true }, std::pair{ "member_functions", false } }) {
				const auto& fns = desc.value(key, nlohmann::json::array());
				G::TextDisabled("%s (%zu)", isGlobal ? T("Global functions") : T("Member functions"), fns.size());
				for (const auto& fn : fns) {
					const auto name = fn.value("name", std::string{});
					const bool sel = papyrusSelectedFn_ == name && papyrusSelectedIsGlobal_ == isGlobal;
					G::PushID(isGlobal ? 1 : 0);
					const bool clicked = G::Selectable(fmtFn(fn).c_str(), sel);
					G::PopID();
					if (clicked) {
						papyrusSelectedFn_ = name;
						papyrusSelectedIsGlobal_ = isGlobal;
						nlohmann::json tmpl = nlohmann::json::array();
						for (const auto& p : fn.value("params", nlohmann::json::array())) {
							const auto t = Core::ToLowerAscii(p.value("type", ""));
							if (t == "int") tmpl.push_back(0);
							else if (t == "float") tmpl.push_back(0.0);
							else if (t == "bool") tmpl.push_back(false);
							else if (t == "string") tmpl.push_back("");
							else if (t.ends_with("[]")) tmpl.push_back(nlohmann::json::array());
							else tmpl.push_back(20);  // FormID (0x14 = player)
						}
						std::snprintf(papyrusArgsBuf_, sizeof(papyrusArgsBuf_), "%s", tmpl.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace).c_str());
					}
				}
			}
			const auto& props = desc.value("properties", nlohmann::json::array());
			if (!props.empty()) {
				G::TextDisabled(T("Properties (%zu)"), props.size());
				for (const auto& p : props) {
					G::BulletText("%s %s", p.value("type", "?").c_str(), p.value("name", "?").c_str());
				}
			}
		}
		G::EndChild();

		if (!papyrusSelectedFn_.empty()) {
			G::Text(T("Call %s.%s"), papyrusScriptBuf_, papyrusSelectedFn_.c_str());
			if (!papyrusSelectedIsGlobal_) {
				G::SetNextItemWidth(120.0f);
				G::InputText(T("Target FormID"), papyrusTargetBuf_, sizeof(papyrusTargetBuf_));
				G::SameLine();
			}
			G::SetNextItemWidth(-80.0f);
			G::InputText("##papargs", papyrusArgsBuf_, sizeof(papyrusArgsBuf_));
			G::SameLine();
			if (G::Button(T("Call"), ImVec2(70.0f, 0.0f))) {
				const auto callId = std::format("ui:{}", ++papyrusCallCounter_);
				bool       queued = false;
				if (papyrusSelectedIsGlobal_) {
					queued = Papyrus::PapyrusBridge::DispatchStaticCallEx(papyrusScriptBuf_, papyrusSelectedFn_, papyrusArgsBuf_, callId);
				} else {
					std::uint32_t    target = 0;
					std::string_view sv(papyrusTargetBuf_);
					if (sv.starts_with("0x") || sv.starts_with("0X")) sv.remove_prefix(2);
					std::from_chars(sv.data(), sv.data() + sv.size(), target, 16);
					queued = Papyrus::PapyrusBridge::DispatchMethodCall(target, papyrusScriptBuf_, papyrusSelectedFn_, papyrusArgsBuf_, callId);
				}
				if (!queued) {
					Core::Diagnostics::GetSingleton()->Record("warn", "UI", "Papyrus call could not be queued.");
				}
			}
			G::TextDisabled(T("Args are a JSON array; object params take FormIDs; types are coerced from the VM signature."));
		}

		const auto results = Papyrus::PapyrusBridge::GetRecentUiCallResults();
		if (!results.empty()) {
			G::Separator();
			G::TextUnformatted(T("Results"));
			for (const auto& r : results) {
				G::TextColored(r.ok ? ImVec4(0.55f, 0.95f, 0.55f, 1.0f) : ImVec4(0.95f, 0.35f, 0.35f, 1.0f),
					"%s %s", r.callId.c_str(), r.text.c_str());
			}
		}
	}

	void ControlCenter::DrawCustomWidgets(const SurfaceSpec& a_surface, bool a_interactive, bool a_form)
	{
		auto emitAction = [&](const WidgetSpec& a_w, nlohmann::json a_value) {
			CustomUiManager::GetSingleton()->UpdateWidgetValue(a_surface.id, a_w.id, a_value);
			Engine::EventBridge::GetSingleton()->EmitSyntheticEvent(
				"ui_action",
				"ui",
				nlohmann::json{
					{ "surface_id", a_surface.id },
					{ "widget_id", a_w.id },
					{ "kind", a_w.kind },
					{ "owner", a_surface.owner },
					{ "value", std::move(a_value) }
				});
		};

		// In a form names stand on the left and controls below each other on the right.
		const auto* telemetry = Runtime::RuntimeTelemetry::GetSingleton();
		const float column = a_form ? std::clamp(G::GetContentRegionAvail().x * 0.55f, Style::Em(9.0f), Style::Em(24.0f)) : 0.0f;
		const auto  place = [&](const char* a_label, float a_width) {
			if (!a_form) {
				if (a_width > 0.0f) G::SetNextItemWidth(a_width);
				return a_label;
			}
			Style::FormLabel(a_label, column);
			G::SetNextItemWidth(std::min(Style::Em(13.0f), G::GetContentRegionAvail().x));
			return "##value";
		};

		bool sectionOpen = true;
		for (const auto& raw : a_surface.widgets) {
			auto w = raw;
			w.label = telemetry->ModuleText(a_surface.owner, w.label);
			w.text = w.kind == "input_text" ? w.text : telemetry->ModuleText(a_surface.owner, w.text);
			if (w.kind == "collapsing_header") {
				G::PushID(w.id.c_str());
				const char* lbl = !w.label.empty() ? w.label.c_str() : (!w.text.empty() ? w.text.c_str() : w.id.c_str());
				sectionOpen = G::CollapsingHeader(lbl, w.defaultOpen ? ImGuiTreeNodeFlags_DefaultOpen : 0);
				G::PopID();
				continue;
			}
			if (!sectionOpen) {
				continue;
			}

			G::PushID(w.id.c_str());
			const char* labelStr = !w.label.empty() ? w.label.c_str() : w.id.c_str();
			if (w.kind == "separator") {
				G::Separator();
			} else if (w.kind == "spacing") {
				G::Spacing();
			} else if (w.kind == "same_line") {
				G::SameLine();
			} else if (w.kind == "text") {
				if (a_form) G::TextWrapped("%s", w.text.c_str());
				else G::TextUnformatted(w.text.c_str());
			} else if (w.kind == "colored_text") {
				G::TextColored(ImVec4(w.color[0], w.color[1], w.color[2], w.color[3]), "%s", w.text.c_str());
			} else if (w.kind == "progress_bar") {
				const float barWidth = w.width > 0.0f ? w.width : (a_interactive ? -FLT_MIN : 180.0f);
				const float frac = std::clamp(w.floatVal, 0.0f, 1.0f);
				G::ProgressBar(
					frac,
					ImVec2(barWidth, w.height),
					w.overlayText.empty() ? nullptr : w.overlayText.c_str());
			} else if (a_interactive && w.kind == "button") {
				if (G::Button(labelStr, ImVec2(w.width, w.height))) {
					emitAction(w, true);
				}
			} else if (a_interactive && w.kind == "checkbox") {
				bool val = w.boolVal;
				if (G::Checkbox(labelStr, &val)) {
					emitAction(w, val);
				}
			} else if (a_interactive && w.kind == "slider_float") {
				float val = w.floatVal;
				const char* fmt = w.format.empty() ? "%.2f" : w.format.c_str();
				if (G::SliderFloat(place(labelStr, w.width), &val, w.minVal, w.maxVal, fmt)) {
					emitAction(w, val);
				}
			} else if (a_interactive && w.kind == "slider_int") {
				int         val = w.intVal;
				const int   minI = static_cast<int>(w.minVal);
				const int   maxI = static_cast<int>(w.maxVal);
				if (G::SliderInt(place(labelStr, w.width), &val, minI, maxI)) {
					emitAction(w, val);
				}
			} else if (a_interactive && w.kind == "input_text") {
				std::array<char, 512> buf{};
				std::snprintf(buf.data(), buf.size(), "%s", w.text.c_str());
				if (G::InputText(place(labelStr, w.width), buf.data(), buf.size())) {
					emitAction(w, std::string(buf.data()));
				}
			} else if (a_interactive && w.kind == "combo") {
				int idx = (!w.options.empty())
					? std::clamp(w.intVal, 0, static_cast<int>(w.options.size()) - 1)
					: -1;
				for (auto& option : w.options) option = telemetry->ModuleText(a_surface.owner, option);
				const char* preview = (idx >= 0) ? w.options[static_cast<std::size_t>(idx)].c_str() : "";
				if (G::BeginCombo(place(labelStr, w.width), preview)) {
					for (int i = 0; i < static_cast<int>(w.options.size()); ++i) {
						const bool isSel = (i == idx);
						if (G::Selectable(w.options[static_cast<std::size_t>(i)].c_str(), isSel)) {
							emitAction(w, i);
						}
						if (isSel) {
							G::SetItemDefaultFocus();
						}
					}
					G::EndCombo();
				}
			}
			G::PopID();
		}
	}

	void ControlCenter::DrawHudSurfaces(float a_displayW, float a_displayH, bool a_inMenu, bool a_gamePaused)
	{
		const auto huds = CustomUiManager::GetSingleton()->SnapshotByKind(SurfaceKind::kHud);
		for (const auto& h : huds) {
			if (!h.visible) continue;
			if (a_inMenu && !h.showInMenus) continue;
			if (a_gamePaused && h.hideWhenPaused) continue;

			const float xPos = h.normalizedPos ? (h.posX * a_displayW) : h.posX;
			const float yPos = h.normalizedPos ? (h.posY * a_displayH) : h.posY;
			ImGui::SetNextWindowPos(ImVec2(xPos, yPos), ImGuiCond_Always, ImVec2(h.pivotX, h.pivotY));
			if (h.width > 0.0f || h.height > 0.0f) {
				ImGui::SetNextWindowSize(ImVec2(h.width, h.height), ImGuiCond_Always);
			}
			ImGui::SetNextWindowBgAlpha(h.bgAlpha);

			ImGuiWindowFlags flags =
				ImGuiWindowFlags_NoInputs |
				ImGuiWindowFlags_NoNav |
				ImGuiWindowFlags_NoTitleBar |
				ImGuiWindowFlags_NoResize |
				ImGuiWindowFlags_NoMove |
				ImGuiWindowFlags_NoSavedSettings |
				ImGuiWindowFlags_NoFocusOnAppearing;
			if (h.width <= 0.0f && h.height <= 0.0f) {
				flags |= ImGuiWindowFlags_AlwaysAutoResize;
			}
			if (h.bgAlpha <= 0.0f) {
				flags |= ImGuiWindowFlags_NoBackground;
			}

			if (h.fontSize > 0.0f) ImGui::PushFont(nullptr, h.fontSize);
			const std::string winName = "##SPFHUD_" + h.id;
			if (ImGui::Begin(winName.c_str(), nullptr, flags)) {
				DrawCustomWidgets(h, false);
			}
			ImGui::End();
			if (h.fontSize > 0.0f) ImGui::PopFont();
		}
	}

	void ControlCenter::DrawStandaloneWindows()
	{
		const auto windows = CustomUiManager::GetSingleton()->SnapshotByKind(SurfaceKind::kWindow);
		for (const auto& w : windows) {
			if (!w.visible) continue;

			ImGui::SetNextWindowPos(ImVec2(w.posX, w.posY), ImGuiCond_FirstUseEver, ImVec2(w.pivotX, w.pivotY));
			if (w.width > 0.0f || w.height > 0.0f) {
				ImGui::SetNextWindowSize(
					ImVec2(w.width > 0.0f ? w.width : 380.0f, w.height > 0.0f ? w.height : 260.0f),
					ImGuiCond_FirstUseEver);
			}
			ImGui::SetNextWindowBgAlpha(w.bgAlpha);

			bool openFlag = true;
			const std::string titleWithId = std::format("{}###SPFWIN_{}", w.title, w.id);  // ### keeps the window id when the title changes
			if (ImGui::Begin(titleWithId.c_str(), &openFlag)) {
				DrawCustomWidgets(w, true);
			}
			ImGui::End();

			if (!openFlag) {
				CustomUiManager::GetSingleton()->SetSurfaceVisible(w.id, false);
				Engine::EventBridge::GetSingleton()->EmitSyntheticEvent(
					"ui_window_closed",
					"ui",
					nlohmann::json{ { "surface_id", w.id }, { "owner", w.owner } });
			}
		}
	}

	void ControlCenter::EndFrameHook::thunk(std::uint32_t a_windowID)
	{
		Engine::GameThreadDispatcher::GetSingleton()->FrameBeat();
		Engine::EventBridge::GetSingleton()->RefreshGamePausedState();
		Engine::ProjectileWatcher::GetSingleton()->OnFrame();
		Engine::Subtitles::OnFrame();
		Engine::QuietNpcs::OnFrame();
		VoiceInput::OnFrame();
		Engine::MoreEvents::OnFrame();
		Engine::NpcControl::GetSingleton()->OnFrame();
		Engine::GameApi::OnFrame();
		Engine::BodyDrag::OnFrame();
		auto*      self = GetSingleton();
		auto*      ui = RE::UI::GetSingleton();
		const bool inLoadingMenu = ui && ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME);
		const bool inMainMenu = ui && ui->IsMenuOpen(RE::MainMenu::MENU_NAME);
		const bool inMenu = ui && (
			ui->IsApplicationMenuOpen() ||
			ui->IsItemMenuOpen() ||
			ui->IsModalMenuOpen() ||
			ui->IsMenuOpen(RE::Console::MENU_NAME));
		const bool gamePaused = Engine::EventBridge::GetSingleton()->IsGamePaused();

		const bool controlOpen = !inLoadingMenu && self->IsOpen();
		const bool interactive = !inLoadingMenu && self->HasInteractiveUiOpen();
		const bool draw = self->draw_.load(std::memory_order_acquire);
		const bool hasHud = draw && !inLoadingMenu && (CustomUiManager::GetSingleton()->HasAnyVisibleHud() || VoiceInput::Visible() || Engine::Highlight::HasFrames());

		if (std::exchange(self->wasInteractiveOnFrame_, interactive) != interactive &&
			self->imguiInitialized_.load(std::memory_order_acquire) &&
			self->imguiContext_) {
			ScopedContext ctx(self->imguiContext_);
			ImGui::GetIO().ClearInputKeys();
		}
		self->RaiseWindowHook(interactive && AgentChat::IsOpen());
		self->mouseOver_ = false;  // the drawing below says otherwise

		if (!interactive && !hasHud) {
			if (draw) self->AttachWindowHook();
			if (!self->endFrameHeartbeatLogged_.exchange(true, std::memory_order_acq_rel)) {
				logger::info(
					"[UI::ControlCenter] First EndFrameHook frame reached (hwnd=0x{:X}, wndProcAttached={}).",
					reinterpret_cast<std::uintptr_t>(self->hwnd_),
					origWndProc_ != nullptr);
			}
			self->TellMouseOver();
			self->LockGameControls(false);
			Engine::Observe::OnFrameReady();
			orig(a_windowID);
			return;
		}

		if (!self->endFrameHeartbeatLogged_.exchange(true, std::memory_order_acq_rel)) {
			self->AttachWindowHook();
			logger::info(
				"[UI::ControlCenter] First EndFrameHook frame reached (hwnd=0x{:X}, wndProcAttached={}).",
				reinterpret_cast<std::uintptr_t>(self->hwnd_),
				origWndProc_ != nullptr);
		}

		self->LockGameControls(interactive && !self->OnlyChatOpen());  // the AI walks on while the player writes
		try {
			if (!self->imguiInitialized_.load(std::memory_order_acquire)) {
				self->InitImGui();
			}
			if (self->imguiInitialized_.load(std::memory_order_acquire)) {
				self->RenderOverlay(controlOpen, interactive, inMainMenu, inMenu, gamePaused);
			}
		} catch (const std::exception& e) {
			logger::error("[UI::ControlCenter] Render exception: {}", e.what());
		} catch (...) {
		}
		self->TellMouseOver();

		Engine::Observe::OnFrameReady();
		orig(a_windowID);
	}

	void ControlCenter::ProcessInputQueueHook::thunk(
		RE::BSTEventSource<RE::InputEvent*>* a_dispatcher,
		RE::InputEvent* const*               a_events)
	{
		Engine::ProjectileWatcher::GetSingleton()->OnFrame();
		Engine::NpcControl::GetSingleton()->OnFrame();
		Engine::GameApi::OnFrame();
		Engine::PlayerView::OnFrame();
		Engine::Highlight::OnFrame();
		auto* self = GetSingleton();
		self->MarkDirectInputAlive();
		ScopedQueueHookGuard guard(self->inQueueHookDepth_);

		auto*      ui = RE::UI::GetSingleton();
		const bool loading = ui && ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME);
		if (loading) Engine::PlayerControl::ForgetKeys();
		// While the player writes to the AI, only its keys reach the game. Letters are no steps of the player.
		const bool            chatting = !loading && self->OnlyChatOpen();
		RE::InputEvent* const own = a_events ? *a_events : nullptr;
		RE::InputEvent* const events = chatting ? own : Engine::PlayerControl::AddKeys(self->HasInteractiveUiOpen() ? own : Engine::PlayerControl::NoteOwnKeys(own));

		const auto send = [a_dispatcher](RE::InputEvent* a_first) {
			RE::InputEvent* const out[] = { a_first };
			orig(a_dispatcher, out);
		};

		if (!events || loading) {
			send(chatting ? Engine::PlayerControl::AddKeys(events) : events);
			return;
		}

		if (!self->queueHookHeartbeatLogged_.exchange(true, std::memory_order_acq_rel)) {
			logger::info(
				"[UI::ControlCenter] First ProcessInputQueueHook input batch received (site=0x{:X}).",
				self->inputQueueSite_);
		}

		const ModifierState batchMods = ScanBatchModifiers(events);
		const bool          interactive = self->HasInteractiveUiOpen();
		RE::InputEvent*     first = events;
		RE::InputEvent*     last = events;
		std::size_t         keptCount = 0;

		for (auto* cur = events; cur != nullptr; cur = cur->next) {
			bool suppress = false;

			if (const auto* btn = cur->AsButtonEvent(); btn && btn->IsDown()) {
				suppress = self->HandleButtonEvent(btn, &batchMods, InputSource::kQueueHook);
				if (!suppress && interactive && btn->GetDevice() == RE::INPUT_DEVICE::kMouse) {
					if (btn->GetIDCode() == RE::BSWin32MouseDevice::Key::kWheelUp) {
						self->AddMouseWheel(1.0f);
					} else if (btn->GetIDCode() == RE::BSWin32MouseDevice::Key::kWheelDown) {
						self->AddMouseWheel(-1.0f);
					}
				}
			}

			if (interactive) {
				// What was held when the window opened must be let go in the game too.
				const auto* btn = chatting ? cur->AsButtonEvent() : nullptr;
				suppress = !(btn && btn->IsUp() && btn->HeldDuration() > AgentChat::OpenFor());
			}

			if (suppress) {
				if (cur != last) {
					last->next = cur->next;
				} else {
					last = cur->next;
					first = cur->next;
				}
			} else {
				last = cur;
				++keptCount;
			}
		}

		RE::InputEvent* const kept = keptCount == 0 ? nullptr : first;
		send(chatting ? Engine::PlayerControl::AddKeys(kept) : kept);
	}

	LRESULT CALLBACK ControlCenter::WndProcHook(HWND a_hwnd, UINT a_msg, WPARAM a_wParam, LPARAM a_lParam)
	{
		auto* self = GetSingleton();

		// Raised above a hook that calls this one again (see RaiseWindowHook): then only pass it on.
		static thread_local int depth = 0;
		struct Deeper
		{
			Deeper() { ++depth; }
			~Deeper() { --depth; }
		};
		const auto above = aboveWndProc_.load(std::memory_order_acquire);
		if (depth > 0) return ::CallWindowProcW(origWndProc_, a_hwnd, a_msg, a_wParam, a_lParam);
		const auto pass = [&] {
			if (!above) return ::CallWindowProcW(origWndProc_, a_hwnd, a_msg, a_wParam, a_lParam);
			const Deeper deeper;
			return ::CallWindowProcW(above, a_hwnd, a_msg, a_wParam, a_lParam);
		};

		// Layer 3 emergency hotkey fallback only when DirectInput pipeline hasn't ticked for >1.5s.
		if ((a_msg == WM_KEYDOWN || a_msg == WM_SYSKEYDOWN) &&
			((a_lParam & (static_cast<LPARAM>(1) << 30)) == 0) &&
			!self->IsDirectInputActiveRecently()) {
			const auto vk = static_cast<std::uint32_t>(a_wParam);
			const auto cfg = Core::ConfigManager::GetSingleton()->Get();
			if (!self->HasInteractiveUiOpen() || vk == VK_ESCAPE || (cfg.uiEnabled && vk == cfg.uiToggleVk)) {
				const auto scanCode = static_cast<std::uint32_t>((a_lParam >> 16) & 0xFF);
				if (self->HandleVirtualKeyDown(vk, scanCode, ReadWin32Modifiers(), InputSource::kWndProc)) {
					if (!self->wndProcFallbackLogged_.exchange(true, std::memory_order_acq_rel)) {
						logger::warn("[UI::ControlCenter] Hotkey caught via WndProcHook fallback (DirectInput inactive >1.5s).");
					}
					return TRUE;
				}
			}
		}

		if (self->HasInteractiveUiOpen()) {
			if (a_msg == WM_MOUSEWHEEL) {
				// The wheel already reaches ImGui through the game's DirectInput queue
				// (ProcessInputQueueHook / safety sink); adding it here scrolled twice per notch.
				return TRUE;
			}
			if (self->imguiInitialized_.load(std::memory_order_acquire)) {
				ScopedContext ctx(self->imguiContext_);
				if (ImGui_ImplWin32_WndProcHandler(a_hwnd, a_msg, a_wParam, a_lParam)) {
					return TRUE;
				}
			}
			switch (a_msg) {
			case WM_MOUSEMOVE:
			case WM_LBUTTONDOWN:
			case WM_LBUTTONUP:
			case WM_LBUTTONDBLCLK:
			case WM_RBUTTONDOWN:
			case WM_RBUTTONUP:
			case WM_MBUTTONDOWN:
			case WM_MBUTTONUP:
			case WM_CHAR:
			case WM_KEYDOWN:
			case WM_KEYUP:
				return TRUE;
			default:
				break;
			}
		}

		if (self->imguiInitialized_.load(std::memory_order_acquire) && (a_msg == WM_KEYUP || a_msg == WM_SYSKEYUP)) {
			ScopedContext ctx(self->imguiContext_);
			ImGui_ImplWin32_WndProcHandler(a_hwnd, a_msg, a_wParam, a_lParam);
		}

		if (self->imguiInitialized_.load(std::memory_order_acquire) && a_msg == WM_KILLFOCUS) {
			ScopedContext ctx(self->imguiContext_);
			ImGui::GetIO().ClearInputKeys();
		}

		return pass();
	}
}
