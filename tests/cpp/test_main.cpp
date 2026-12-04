#include "Core/PatchGuard.h"
#include "Core/StringUtils.h"
#include "Engine/CombatRuleEngine.h"
#include "Runtime/PluginRegistry.h"
#include "UI/CustomUiManager.h"
#include "UI/HotkeyInput.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

#define SPF_CHECK(cond)                                                                         \
	do {                                                                                        \
		if (!(cond)) {                                                                          \
			std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << " -> " #cond << "\n";     \
			std::exit(1);                                                                       \
		}                                                                                       \
	} while (false)

namespace
{
	bool DummyAddCallback(const char* a_args, char* a_out, uint32_t a_cap, void* a_user)
	{
		const auto* prefix = static_cast<const char*>(a_user);
		const std::string res = std::string("{\"ok\":true,\"prefix\":\"") +
			(prefix ? prefix : "") + "\",\"args\":" + (a_args ? a_args : "{}") + "}";
		if (res.size() + 1 > a_cap) return false;
		std::memcpy(a_out, res.c_str(), res.size() + 1);
		return true;
	}

	void TestStringUtils()
	{
		SPF_CHECK(SPF::Core::TrimAscii(" \t Hello \r\n") == "Hello");
		SPF_CHECK(SPF::Core::TrimAscii("   ").empty());
		SPF_CHECK(SPF::Core::ToLowerAscii("HeLLo_0x14!") == "hello_0x14!");
	}

	void TestPatchGuard()
	{
		SPF_CHECK(!SPF::Core::IsRelCallSite(0));
		const std::uint8_t fakeNoCall[8]{ 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 };
		SPF_CHECK(!SPF::Core::IsRelCallSite(reinterpret_cast<std::uintptr_t>(fakeNoCall)));
	}

	void TestCombatRuleEngine()
	{
		auto* engine = SPF::Engine::CombatRuleEngine::GetSingleton();
		engine->ClearAllRules();

		engine->AddOrUpdateRule(SPF::Engine::DamageRule{
			"ward_shield",
			0,
			0,
			true,
			false,
			0.5f,
			-5.0f,
			false,
			0,
			true
		});

		const auto rPlayer = engine->Evaluate(0x14, 0xABCDEF, 100.0f, 1000);
		SPF_CHECK(!rPlayer.cancelled);
		SPF_CHECK(std::fabs(rPlayer.finalDamage - 45.0f) < 0.001f);
		SPF_CHECK(rPlayer.matchedRuleIds.size() == 1 && rPlayer.matchedRuleIds[0] == "ward_shield");

		const auto rNpc = engine->Evaluate(0x12345, 0x14, 100.0f, 1000);
		SPF_CHECK(!rNpc.cancelled);
		SPF_CHECK(std::fabs(rNpc.finalDamage - 100.0f) < 0.001f);
		SPF_CHECK(rNpc.matchedRuleIds.empty());

		engine->AddOrUpdateRule(SPF::Engine::DamageRule{
			"god_parry",
			0,
			0xABCDEF,
			true,
			false,
			1.0f,
			0.0f,
			true,
			2000,
			true
		});

		const auto rParry = engine->Evaluate(0x14, 0xABCDEF, 100.0f, 1500);
		SPF_CHECK(rParry.cancelled);
		SPF_CHECK(rParry.finalDamage == 0.0f);

		const auto rExpired = engine->Evaluate(0x14, 0xABCDEF, 100.0f, 2500);
		SPF_CHECK(!rExpired.cancelled);
		SPF_CHECK(std::fabs(rExpired.finalDamage - 45.0f) < 0.001f);

		engine->ClearSessionRules();
		SPF_CHECK(engine->ListRules().empty());

		engine->AddOrUpdateRule(SPF::Engine::DamageRule{
			"rule_a1", 0, 0, true, false, 0.8f, 0.0f, false, 0, true, "mod_a"
		});
		engine->AddOrUpdateRule(SPF::Engine::DamageRule{
			"rule_b1", 0, 0, true, false, 0.9f, 0.0f, false, 0, true, "mod_b"
		});
		SPF_CHECK(engine->ClearOwnerRules("mod_a") == 1);
		const auto remaining = engine->ListRules();
		SPF_CHECK(remaining.size() == 1 && remaining[0].id == "rule_b1" && remaining[0].owner == "mod_b");
		engine->ClearAllRules();
	}

	void TestPluginRegistryAndCApi()
	{
		auto* reg = SPF::Runtime::PluginRegistry::GetSingleton();
		reg->ClearForTests();

		bool        emitted = false;
		std::string emittedName;
		std::string emittedSource;
		std::string emittedPayload;
		reg->SetHostHooks(
			[&](const char* a_name, const char* a_src, const char* a_payload) {
				emitted = true;
				emittedName = a_name ? a_name : "";
				emittedSource = a_src ? a_src : "";
				emittedPayload = a_payload ? a_payload : "";
			},
			[]() -> bool { return true; });

		const auto* api = reg->GetApiV1();
		SPF_CHECK(api != nullptr);
		SPF_CHECK(api->api_version == SPF_PLUGIN_API_VERSION);
		SPF_CHECK(api->is_runtime_ready());

		SPF_CHECK(api->register_plugin("SampleExt", "1.2.0"));
		char userTag[] = "ok_tag";
		SPF_CHECK(api->register_command(
			"SampleExt",
			"ping",
			"Test command",
			R"({"args":["x"],"returns":"object"})",
			&DummyAddCallback,
			userTag));

		SPF_CHECK(api->emit_event("sample_evt", "SampleExt", R"({"val":7})"));
		SPF_CHECK(emitted && emittedName == "sample_evt" && emittedSource == "SampleExt" && emittedPayload == R"({"val":7})");

		const auto list = reg->ListPlugins();
		SPF_CHECK(list.size() == 1 && list[0].id == "SampleExt" && list[0].commands.size() == 1);

		const auto [ok, out] = reg->InvokeCommand("SampleExt", "ping", R"({"v":1})");
		SPF_CHECK(ok);
		SPF_CHECK(out.find("ok_tag") != std::string::npos);

		const auto [badOk, _] = reg->InvokeCommand("SampleExt", "missing", "{}");
		SPF_CHECK(!badOk);

		const auto probes = reg->ProbeOptionalSkyrimPlugins();
		SPF_CHECK(probes.size() == 3);
		reg->ClearForTests();
	}

	void TestCustomUiManager()
	{
		auto* ui = SPF::UI::CustomUiManager::GetSingleton();
		ui->ClearAll();
		SPF_CHECK(!ui->HasAnyVisibleHud());
		SPF_CHECK(!ui->HasAnyVisibleInteractiveWindow());

		std::string err;
		SPF_CHECK(!ui->UpsertSurfaceFromJson("not-json", &err));
		SPF_CHECK(!err.empty());
		SPF_CHECK(!ui->UpsertSurfaceFromJson(R"({"title":"no id"})"));

		SPF_CHECK(ui->UpsertSurfaceFromJson(R"({
			"id": "status_hud",
			"title": "HUD",
			"owner": "mod_a",
			"kind": "hud",
			"visible": true,
			"x": 0.1,
			"y": 0.2,
			"widgets": [
				{"id": "lbl", "kind": "text", "text": "HP: 100"},
				{"id": "bar", "kind": "progress_bar", "float_val": 0.75}
			]
		})"));
		SPF_CHECK(ui->HasAnyVisibleHud());
		SPF_CHECK(!ui->HasAnyVisibleInteractiveWindow());

		SPF_CHECK(ui->UpsertSurfaceFromJson(R"({
			"id": "mod_settings",
			"title": "Settings",
			"owner": "mod_a",
			"kind": "mcm",
			"widgets": [
				{"id": "opt1", "kind": "checkbox", "label": "Enabled", "bool_val": true},
				{"id": "opt2", "kind": "slider_int", "label": "Count", "int_val": 5, "min": 1, "max": 10}
			]
		})"));

		SPF_CHECK(ui->UpsertSurfaceFromJson(R"({
			"id": "popup_win",
			"title": "Popup",
			"owner": "mod_b",
			"kind": "window",
			"visible": true,
			"widgets": [
				{"id": "btn", "kind": "button", "label": "Go"}
			]
		})"));
		SPF_CHECK(ui->HasAnyVisibleInteractiveWindow());

		SPF_CHECK(ui->UpdateWidgetValue("mod_settings", "opt1", false));
		SPF_CHECK(ui->UpdateWidgetValue("mod_settings", "opt2", 8));
		const auto mcmSnap = ui->SnapshotByKind(SPF::UI::SurfaceKind::kMcm);
		SPF_CHECK(mcmSnap.size() == 1);
		SPF_CHECK(mcmSnap[0].widgets.size() == 2);
		SPF_CHECK(mcmSnap[0].widgets[0].boolVal == false);
		SPF_CHECK(mcmSnap[0].widgets[1].intVal == 8);

		const auto hidden = ui->HideAllInteractiveWindows();
		SPF_CHECK(hidden.size() == 1 && hidden[0] == "popup_win");
		SPF_CHECK(!ui->HasAnyVisibleInteractiveWindow());

		SPF_CHECK(ui->SetSurfaceVisible("popup_win", true));
		SPF_CHECK(ui->HasAnyVisibleInteractiveWindow());

		SPF_CHECK(ui->ClearOwner("mod_a") == 2);
		SPF_CHECK(!ui->HasAnyVisibleHud());
		SPF_CHECK(ui->HasAnyVisibleInteractiveWindow());
		ui->ClearAll();
		SPF_CHECK(!ui->HasAnyVisibleInteractiveWindow());
	}

	void TestHotkeyInput()
	{
		using SPF::UI::ModifierState;
		using SPF::UI::ModifiersDisagree;
		using SPF::UI::ResolveEffectiveModifiers;
		using SPF::UI::ScanCodeToVkPure;

		// DirectInput scan code to Win32 VK mapping
		SPF_CHECK(ScanCodeToVkPure(0x3Bu) == 0x70u);  // F1
		SPF_CHECK(ScanCodeToVkPure(0x3Fu) == 0x74u);  // F5
		SPF_CHECK(ScanCodeToVkPure(0x40u) == 0x75u);  // F6
		SPF_CHECK(ScanCodeToVkPure(0x43u) == 0x78u);  // F9
		SPF_CHECK(ScanCodeToVkPure(0x57u) == 0x7Au);  // F11
		SPF_CHECK(ScanCodeToVkPure(0x58u) == 0x7Bu);  // F12
		SPF_CHECK(ScanCodeToVkPure(0x01u) == 0x1Bu);  // ESC
		SPF_CHECK(ScanCodeToVkPure(0x1Eu) == 'A');
		SPF_CHECK(ScanCodeToVkPure(0x2Cu) == 'Z');
		SPF_CHECK(ScanCodeToVkPure(0x02u) == '1');
		SPF_CHECK(ScanCodeToVkPure(0x0Bu) == '0');
		SPF_CHECK(ScanCodeToVkPure(0xD2u) == 0x2Du);  // INSERT
		SPF_CHECK(ScanCodeToVkPure(0xD3u) == 0x2Eu);  // DELETE
		SPF_CHECK(ScanCodeToVkPure(0xC8u) == 0x26u);  // UP
		SPF_CHECK(ScanCodeToVkPure(0xD1u) == 0x22u);  // PGDN

		// 1) Stuck Win32 Alt/Ctrl must NOT poison DirectInput Shift+F*
		{
			const ModifierState di{ true, false, false };
			const ModifierState batch{ false, false, false };
			const ModifierState stuckWin{ true, false, true };
			const auto eff = ResolveEffectiveModifiers(true, di, batch, stuckWin);
			SPF_CHECK(eff == (ModifierState{ true, false, false }));
			SPF_CHECK(ModifiersDisagree(di, stuckWin));
		}

		// 2) DirectInput Shift=1 works even when Win32 Shift=0
		{
			const auto eff = ResolveEffectiveModifiers(
				true,
				ModifierState{ true, false, false },
				ModifierState{},
				ModifierState{});
			SPF_CHECK(eff == (ModifierState{ true, false, false }));
		}

		// 3) Same-frame batch modifier catches Shift pressed alongside key
		{
			const auto eff = ResolveEffectiveModifiers(
				true,
				ModifierState{},
				ModifierState{ true, false, false },
				ModifierState{});
			SPF_CHECK(eff == (ModifierState{ true, false, false }));
		}

		// 4) Win32-only macro Shift (no Alt/Ctrl) accepted when DirectInput has no modifiers
		{
			const auto eff = ResolveEffectiveModifiers(
				true,
				ModifierState{},
				ModifierState{},
				ModifierState{ true, false, false });
			SPF_CHECK(eff == (ModifierState{ true, false, false }));
		}

		// 5) Bare F5 stays unmodified
		{
			const auto eff = ResolveEffectiveModifiers(
				true,
				ModifierState{},
				ModifierState{},
				ModifierState{});
			SPF_CHECK(eff == (ModifierState{ false, false, false }));
		}

		// 6) When DirectInput keyboard state is unavailable, Win32 state is used verbatim
		{
			const ModifierState win{ true, true, false };
			SPF_CHECK(ResolveEffectiveModifiers(false, ModifierState{}, ModifierState{}, win) == win);
		}
	}
}

int main()
{
	TestStringUtils();
	TestPatchGuard();
	TestCombatRuleEngine();
	TestPluginRegistryAndCApi();
	TestCustomUiManager();
	TestHotkeyInput();
	std::cout << "[SPF] All C++ offline unit tests passed (6 suites).\n";
	return 0;
}
