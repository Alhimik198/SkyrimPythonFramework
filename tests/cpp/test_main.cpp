#include "Core/PatchGuard.h"
#include "Core/StringUtils.h"
#include "Engine/CombatRuleEngine.h"
#include "Engine/ArmIk.h"
#include "Engine/Overlap.h"
#include "Engine/PathLine.h"
#include "Engine/Picture.h"
#include "Engine/PumpUntil.h"
#include "Engine/SaveRules.h"
#include "Engine/SavingRules.h"
#include "Runtime/PluginRegistry.h"
#include "UI/CustomUiManager.h"
#include "UI/HotkeyInput.h"
#include "UI/NumberFormat.h"

#include <atomic>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <mutex>
#include <thread>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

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
		SPF_CHECK(hidden.size() == 1 && hidden[0].first == "popup_win");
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

	void TestArmIk()
	{
		using namespace SPF::Engine::ArmIk;
		// Seated: the shoulder 40 above the spine, the arm hangs with a bent elbow, 20 + 18 long
		const Pose rest{ { 0, 0, 50 }, { 8, 2, 90 }, { 10, 0, 70.2f }, { 10, 17, 64 } };
		const auto off = [&](const Vec& a_to, float a_weight) { return Length(Reach(rest, a_to, a_weight).pose.hand - a_to); };
		const auto same = [](float a, float b) { return std::abs(a - b) < 0.05f; };

		for (const Vec to : { Vec{ 10, 30, 75 }, Vec{ -15, 25, 80 }, Vec{ 5, 48, 72 }, Vec{ 25, 20, 95 } }) SPF_CHECK(off(to, 1.0f) < 1.0f);
		// Near things need no leaning, far ones do, and what is out of reach is only pointed at
		SPF_CHECK(same(Reach(rest, { 10, 25, 80 }, 1.0f).lean.m[2][2], 1.0f));
		SPF_CHECK(Reach(rest, { 5, 48, 72 }, 1.0f).lean.m[2][2] < 0.999f);
		const auto distant = Reach(rest, { 0, 200, 70 }, 1.0f);
		SPF_CHECK(distant.pose.hand.y > 50.0f && same(Length(distant.pose.elbow - distant.pose.shoulder), Length(rest.elbow - rest.shoulder)));
		// Bones keep their length, the movement begins at the pose of the animation and is even
		for (float w = 0.0f; w <= 1.0f; w += 0.25f) {
			const auto at = Reach(rest, { 5, 48, 72 }, w).pose;
			SPF_CHECK(same(Length(at.hand - at.elbow), Length(rest.hand - rest.elbow)));
		}
		SPF_CHECK(off({ 5, 48, 72 }, 0.0f) > off({ 5, 48, 72 }, 0.5f) && off({ 5, 48, 72 }, 0.5f) > off({ 5, 48, 72 }, 1.0f));
		SPF_CHECK(same(Length(Reach(rest, { 5, 48, 72 }, 0.0f).pose.hand - rest.hand), 0.0f));
		// The turns put together give the same hand as the bones will
		const auto bend = Reach(rest, { 5, 48, 72 }, 0.7f);
		const auto body = [&](const Vec& a) { return rest.spine + bend.lean * (a - rest.spine); };
		const Vec  elbow = body(rest.shoulder) + bend.upper * (body(rest.elbow) - body(rest.shoulder));
		const Vec  hand = elbow + bend.upper * (bend.fore * (bend.lean * (rest.hand - rest.elbow)));
		SPF_CHECK(Length(hand - bend.pose.hand) < 0.05f);
		// Poses that make no sense leave the bones alone or at least finite
		const auto sane = [](const Bend& a_b) { return std::isfinite(a_b.pose.hand.x + a_b.lean.m[0][0] + a_b.fore.m[0][0] + a_b.upper.m[0][0]); };
		SPF_CHECK(sane(Reach({ { 0, 0, 50 }, { 8, 2, 90 }, { 8, 2, 90 }, { 8, 2, 90 } }, { 5, 48, 72 }, 1.0f)));
		SPF_CHECK(sane(Reach(rest, rest.shoulder, 1.0f)) && sane(Reach(rest, rest.spine, 1.0f)) && sane(Reach(rest, { 0, 0, 300 }, 1.0f)));
		SPF_CHECK(sane(Reach({ { 0, 0, 50 }, { 8, 2, 90 }, { 8, 2, 40 }, { 8, 2, 45 } }, { 5, 48, 72 }, 1.0f)));
		// A straight arm has no plane of its own
		SPF_CHECK(Length(Reach({ { 0, 0, 50 }, { 8, 0, 90 }, { 8, 0, 70 }, { 8, 0, 52 } }, { 8, 25, 80 }, 1.0f).pose.hand - Vec{ 8, 25, 80 }) < 1.0f);
	}

	void TestPathLine()
	{
		using namespace SPF::Engine::PathLine;
		struct P
		{
			float x, y, z;
		};
		const auto length = [](const std::vector<P>& a_line) {
			float out = 0.0f;
			for (std::size_t i = 1; i < a_line.size(); ++i) out += std::hypot(a_line[i].x - a_line[i - 1].x, a_line[i].y - a_line[i - 1].y);
			return out;
		};

		// 1) A wide straight field: a straight line, whatever way round the edges are given; it climbs evenly
		std::vector<Gate<P>> gates;
		for (int i = 1; i < 10; ++i) {
			P a{ i * 100.0f, -300.0f, i * 10.0f }, b{ i * 100.0f, 200.0f, i * 10.0f };
			if (i % 2) std::swap(a, b);
			gates.push_back(MakeGate(a, b, P{ i * 100.0f - 50.0f, 0.0f, 0.0f }, 28.0f));
			SPF_CHECK(std::abs(gates.back().left.y - 172.0f) < 0.1f && std::abs(gates.back().right.y + 272.0f) < 0.1f);
		}
		auto line = Pull(P{ 0, 0, 0 }, gates, P{ 1000, 50, 100 });
		SPF_CHECK(std::abs(length(line) - std::hypot(1000.0f, 50.0f)) < 0.5f);
		SPF_CHECK(line.size() == 11 && std::abs(line[5].z - 50.0f) < 0.1f);

		// 2) Around a corner on the left, then around one on the right, a body's width off each
		gates = {
			MakeGate(P{ 100, 0, 0 }, P{ 100, 100, 0 }, P{ 0, 50, 0 }, 28.0f),
			MakeGate(P{ 100, 100, 0 }, P{ 200, 100, 0 }, P{ 150, 50, 0 }, 28.0f),
			MakeGate(P{ 200, 200, 0 }, P{ 200, 300, 0 }, P{ 150, 250, 0 }, 28.0f),
		};
		line = Pull(P{ 0, 50, 0 }, gates, P{ 900, 250, 0 });
		const float zigzag = 150.0f + 50.0f + 180.0f + 700.0f;
		SPF_CHECK(length(line) < zigzag && length(line) > std::hypot(900.0f, 200.0f));
		for (const auto& gate : gates) {
			bool through = false;
			for (std::size_t i = 1; i < line.size(); ++i) {
				through |= Side(gate.left, gate.right, line[i - 1]) * Side(gate.left, gate.right, line[i]) <= 0.01f;
			}
			SPF_CHECK(through);
		}
		SPF_CHECK(line.back().x == 900.0f && line.back().y == 250.0f);

		// 3) No gates: from one point to the other
		SPF_CHECK(Pull(P{ 0, 0, 0 }, std::vector<Gate<P>>{}, P{ 5, 5, 0 }).size() == 2);

		// 4) Any row of gates ends, stays inside every gate and is not longer than through the middles
		std::uint32_t seed = 7;
		const auto    random = [&](float a_from, float a_to) {
			seed = seed * 1664525u + 1013904223u;
			return a_from + (a_to - a_from) * static_cast<float>(seed >> 8) / 16777216.0f;
		};
		for (int round = 0; round < 500; ++round) {
			gates.clear();
			std::vector<P> middles{ P{ 0, 0, 0 } };
			for (int i = 1; i <= 12; ++i) {
				const float x = i * 100.0f, low = random(-400, 300);
				gates.push_back({ P{ x, low + random(60, 400), 0 }, P{ x, low, 0 } });
				middles.push_back(Between(gates.back().left, gates.back().right, 0.5f));
			}
			middles.push_back({ 1300, random(-300, 300), 0 });
			line = Pull(middles.front(), gates, middles.back());
			SPF_CHECK(length(line) <= length(middles) + 0.5f);
			SPF_CHECK(line.size() == 14);
			for (int i = 0; i < 12; ++i) {
				SPF_CHECK(std::abs(line[i + 1].x - gates[i].left.x) < 0.1f);
				SPF_CHECK(line[i + 1].y <= gates[i].left.y + 0.1f && line[i + 1].y >= gates[i].right.y - 0.1f);
			}
		}
	}
}

namespace
{
	void TestSaveRules()
	{
		using namespace SPF::Engine::SaveRules;
		using nlohmann::json;

		// Two saves want different things at one id: ours moves away, somebody else's stays.
		SPF_CHECK(DecideClone(false, false, false) == CloneStep::kFree);
		SPF_CHECK(DecideClone(true, true, true) == CloneStep::kAdopt);
		SPF_CHECK(DecideClone(true, true, false) == CloneStep::kReplace);
		SPF_CHECK(DecideClone(true, false, true) == CloneStep::kBlocked);

		// An edit made before cloning belongs to the clone too.
		std::vector<json> ops{ { { "op", "weapon" }, { "form", "sword" }, { "damage", 100 }, { "speed", 2 } },
			{ { "op", "clone" }, { "template", "sword" }, { "key", "clone:1" } } };
		json              edit{ { "op", "weapon" }, { "form", "sword" }, { "damage", 20 } };
		Compact(ops, edit);
		SPF_CHECK(ops.size() == 2 && ops[0]["damage"] == 100 && !edit.contains("speed"));
		ops.push_back(edit);
		edit = { { "op", "weapon" }, { "form", "sword" }, { "speed", 3 } };
		Compact(ops, edit);
		SPF_CHECK(ops.size() == 2 && edit["damage"] == 20 && edit["speed"] == 3);
		// Keywords replace each other one by one, edits of others stay.
		ops = { { { "op", "kw_add" }, { "form", "a" }, { "keyword", "X" } }, { { "op", "kw_add" }, { "form", "a" }, { "keyword", "Y" } },
			{ { "op", "name" }, { "form", "a" }, { "value", "n" } }, { { "op", "name" }, { "form", "b" }, { "value", "n" } } };
		edit = { { "op", "kw_remove" }, { "form", "a" }, { "keyword", "X" } };
		Compact(ops, edit);
		SPF_CHECK(ops.size() == 3 && ops[0]["keyword"] == "Y");
		edit = { { "op", "name" }, { "form", "a" }, { "value", "m" } };
		Compact(ops, edit);
		SPF_CHECK(ops.size() == 2 && ops[1]["form"] == "b" && edit["value"] == "m");

		constexpr std::uint32_t kGuard = 0x0001A696, kSpawned = 0xFF000912, kBandit = 0x0003DEFC, kMage = 0x0003DF17;
		SPF_CHECK(DecideUndo(kGuard, false, false, 0, 0, 999.0f) == UndoStep::kWait);  // a guard comes back some day
		SPF_CHECK(DecideUndo(kGuard, true, true, 0, 0, 1.0f) == UndoStep::kApply);
		SPF_CHECK(DecideUndo(kGuard, true, false, 0, 0, 1.0f) == UndoStep::kDrop);
		SPF_CHECK(DecideUndo(kSpawned, false, false, kBandit, 0, 5.0f) == UndoStep::kWait);
		SPF_CHECK(DecideUndo(kSpawned, false, false, kBandit, 0, 61.0f) == UndoStep::kDrop);
		SPF_CHECK(DecideUndo(kSpawned, true, true, kBandit, kBandit, 5.0f) == UndoStep::kApply);
		SPF_CHECK(DecideUndo(kSpawned, true, true, kBandit, kMage, 5.0f) == UndoStep::kDrop);  // the id went to another
		SPF_CHECK(DecideUndo(kSpawned, true, true, kBandit, 0, 5.0f) == UndoStep::kDrop);
		SPF_CHECK(DecideUndo(kSpawned, true, true, 0, kMage, 0.0f) == UndoStep::kApply);  // saves of older versions
	}
}

namespace
{
	void TestNumberFormat()
	{
		using SPF::UI::SafeNumberFormat;
		for (const char* good : { "%.2f", "%5.1f m", "%.0f%%", "+%+g", "%-04.1F" }) SPF_CHECK(SafeNumberFormat(good) == good);
		for (const char* bad : { "%s", "%n", "%d", "%f %f", "no number", "%", "%.", "%*f", "%.999999f", "%lf", "100%" }) SPF_CHECK(SafeNumberFormat(bad) == "%.2f");
	}
}

namespace
{
	void TestPicture()
	{
		using namespace SPF::Engine;
		using Picked = std::vector<std::size_t>;
		const std::vector<double> times{ 0.0, 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 1.0 };
		SPF_CHECK((PickFrames(times, 0.0, 1.0, 3) == Picked{ 0, 5, 10 }));
		SPF_CHECK((PickFrames(times, 0.5, 9.0, 2) == Picked{ 5, 10 }));
		SPF_CHECK((PickFrames(times, 0.8, 1.0, 6) == Picked{ 8, 9, 10 }));  // each one once
		SPF_CHECK((PickFrames(times, 0.0, 1.0, 1) == Picked{ 10 }));
		SPF_CHECK(PickFrames(times, 2.0, 3.0, 4).empty() && PickFrames({}, 0.0, 1.0, 4).empty());
		SPF_CHECK(HalvesFor(1920, 400) == 2 && HalvesFor(3840, 400) == 3 && HalvesFor(960, 400) == 1 && HalvesFor(300, 400) == 0);
		SPF_CHECK(ColumnsFor(1) == 1 && ColumnsFor(4) == 2 && ColumnsFor(6) == 3 && ColumnsFor(12) == 4);

		const std::uint8_t ten[4] = { 0xFF, 0x03, 0x00, 0x00 };  // red alone
		const auto         red = ToBgr(ten, 4, 1, 1, Pixels::kTen);
		SPF_CHECK(red.bgr[0] == 0 && red.bgr[1] == 0 && red.bgr[2] == 255);

		const auto sheet = Sheet({ Picture(160, 100, 10), Picture(160, 100, 20), Picture(160, 100, 30), Picture(160, 100, 200) }, { "-1.5", "-1.0", "-0.5", "0.0" });
		SPF_CHECK(sheet.width == 324 && sheet.height == 204);
		const auto dot = [&](std::uint32_t a_x, std::uint32_t a_y) { return static_cast<int>(sheet.bgr[(static_cast<std::size_t>(a_y) * sheet.width + a_x) * 3]); };
		SPF_CHECK(dot(150, 90) == 10 && dot(320, 90) == 20 && dot(150, 200) == 30 && dot(323, 203) == 200);
		SPF_CHECK(dot(161, 50) == 40 && dot(4, 4) == 255);  // between the frames; the box of the number
		Picture tiny(8, 8);
		DrawNumber(tiny, -5, -5, 3, "12.5", 0xFFFFFF);  // over the edge: nothing breaks
	}
}

namespace
{
	// The game thread waits for a script that itself asks the game: neither may block the other.
	void TestPumpUntil()
	{
		using namespace std::chrono;
		std::mutex                        lock;
		std::condition_variable           wake;
		std::deque<std::function<void()>> queue;
		std::atomic<bool>                 done{ false };
		const auto                        put = [&](std::function<void()> a_fn) {
			{
				std::scoped_lock lk(lock);
				queue.push_back(std::move(a_fn));
			}
			wake.notify_all();
		};
		const auto run = [&] {
			while (true) {
				std::function<void()> fn;
				{
					std::scoped_lock lk(lock);
					if (queue.empty()) return;
					fn = std::move(queue.front());
					queue.pop_front();
				}
				fn();
			}
		};
		const auto wait = [&](milliseconds a_time) {
			std::unique_lock lk(lock);
			wake.wait_for(lk, a_time, [&] { return done || !queue.empty(); });
		};

		int         answers = 0, final = 0;  // game thread only
		std::thread script([&] {
			for (int i = 0; i < 50; ++i) {
				std::promise<int> answer;
				put([&] { answer.set_value(++answers); });
				if (answer.get_future().get() != i + 1) std::exit(1);
			}
			put([&] { final = 1; });  // nobody waits for it, but it must be done too
			done = true;
			wake.notify_all();
		});
		SPF_CHECK(SPF::Engine::PumpUntil(steady_clock::now() + 5s, run, wait, [&] { return done.load(); }));
		SPF_CHECK(answers == 50 && final == 1);
		script.join();

		const auto began = steady_clock::now();  // a script that hangs holds the game no longer than allowed
		SPF_CHECK(!SPF::Engine::PumpUntil(began + 40ms, run, [&](milliseconds a_time) { std::this_thread::sleep_for(a_time); }, [] { return false; }));
		SPF_CHECK(steady_clock::now() - began >= 40ms && steady_clock::now() - began < 2s);
	}
}

namespace
{
	void TestSavingRules()
	{
		using namespace SPF::Engine;
		using enum WhileSaving;
		for (const bool standIn : { false, true }) {
			for (const char* tag : { "SaveGame", "LoadGame", "RunConsole" }) SPF_CHECK(DecideWhileSaving(tag, false, standIn) == kLater);
			for (const char* tag : { "GetPlayerSnapshot", "ReadBatch", "HasPerk", "LookupForm" }) SPF_CHECK(DecideWhileSaving(tag, true, standIn) == kRun);
			SPF_CHECK(DecideWhileSaving("SetGlobalValue", false, standIn) == kRun);
		}
		SPF_CHECK(DecideWhileSaving("MoveTo", false, false) == kRun && DecideWhileSaving("PlaceAtMe", true, false) == kRun);
		for (const char* tag : { "MoveTo", "SetDisabled", "DeleteDoomed", "EmitGameLoaded", "PapyrusDispatchStaticEx" }) SPF_CHECK(DecideWhileSaving(tag, false, true) == kLater);
		for (const char* tag : { "PlaceAtMe", "CloneForm", "PlayerUiState", "PapyrusGetProperty", "GetNavmesh", "HasLineOfSight" }) SPF_CHECK(DecideWhileSaving(tag, true, true) == kRefuse);
	}
}

namespace
{
	void TestOverlap()
	{
		using namespace SPF::Engine::Overlap;
		const std::array<Vec, 3> straight{ Vec{ 1, 0, 0 }, Vec{ 0, 1, 0 }, Vec{ 0, 0, 1 } };
		const auto               close = [](double a, double b) { return std::abs(a - b) < 0.02; };
		const auto               cube = [&](double x, double y, double z, double half) { return MakeBox({ x, y, z }, straight, { half, half, half }); };

		SPF_CHECK(close(Touch(cube(0, 0, 0, 10), cube(17, 0, 0, 10)).depth, 3.0));
		SPF_CHECK(Touch(cube(0, 0, 0, 10), cube(21, 0, 0, 10)).depth == 0.0);
		SPF_CHECK(close(Touch(cube(0, 0, 0, 10), cube(0, 0, 0, 2)).depth, 12.0));  // one inside the other
		// Far from the middle of the world the answer is the same.
		SPF_CHECK(close(Touch(cube(170000, -96000, 11000, 10), cube(170017, -96000, 11000, 10)).depth, 3.0));

		// Turned by 45 degrees: a corner reaches farther than a side, and the boxes around them lie.
		const double             s = std::sqrt(0.5);
		const std::array<Vec, 3> turned{ Vec{ s, s, 0 }, Vec{ -s, s, 0 }, Vec{ 0, 0, 1 } };
		SPF_CHECK(close(Touch(MakeBox({ 0, 0, 0 }, turned, { 10, 10, 10 }), cube(22, 0, 0, 10)).depth, 10 * std::sqrt(2.0) - 12));
		SPF_CHECK(Touch(MakeBox({ 0, 0, 0 }, turned, { 10, 10, 10 }), cube(18, 18, 0, 10)).depth == 0.0);

		// A leg beside a wall, touching it, and with its bone in it.
		const auto wall = MakeTriangle({ 0, -100, 0 }, { 0, 100, 0 }, { 0, 0, 200 });
		SPF_CHECK(Touch(MakeCapsule({ 12, 0, 20 }, { 12, 0, 60 }, 10), wall).depth == 0.0);
		const auto touch = Touch(MakeCapsule({ 6, 0, 20 }, { 6, 0, 60 }, 10), wall);
		SPF_CHECK(close(touch.depth, 4.0) && std::abs(touch.pos.x) < 4 && touch.pos.z > 19 && touch.pos.z < 61);
		SPF_CHECK(close(Touch(MakeCapsule({ -3, 0, 30 }, { 40, 0, 30 }, 10), wall).depth, 13.0));
		SPF_CHECK(Touch(MakeCapsule({ -3, 150, 30 }, { 40, 150, 30 }, 10), wall).depth == 0.0);  // past its edge

		// A hull without a list of edges finds nearly the same as the box it is.
		std::vector<Vec> corners;
		for (int i = 0; i < 8; ++i) corners.push_back({ i & 1 ? 10.0 : -10.0, i & 2 ? 10.0 : -10.0, i & 4 ? 10.0 : -10.0 });
		const auto hull = MakeHull(corners, {});
		SPF_CHECK(close(Touch(hull, cube(17, 0, 0, 10)).depth, 3.0));
		SPF_CHECK(std::abs(Touch(MakeBox({ 0, 0, 0 }, turned, { 10, 10, 10 }), MakeHull(MakeBox({ 22, 0, 0 }, straight, { 10, 10, 10 }).points, {})).depth - 2.142) < 0.1);
		SPF_CHECK(close(Touch(MakeCapsule({ 0, 0, 12 }, { 0, 0, 12 }, 5), hull).depth, 3.0));

		// A stool as Havok keeps it: 8 to 40 and 7 more around, so it stands on 1.
		const auto stool = MakeBox({ 0, 0, 24 }, straight, { 8, 8, 16 }, 7);
		SPF_CHECK(close(Touch(stool, MakeCapsule({ -50, 0, 0 }, { 50, 0, 0 }, 2)).depth, 1.0));
		SPF_CHECK(Touch(stool, MakeCapsule({ -50, 0, 0 }, { 50, 0, 0 }, 0.5)).depth == 0.0);

		const auto meeting = Meet({ cube(0, 0, 0, 10), cube(100, 0, 0, 10) }, { cube(17, 0, 0, 10), cube(119, 0, 0, 10), cube(500, 0, 0, 10) }, 2.0);
		SPF_CHECK(meeting.count == 1 && close(meeting.depth, 3.0));  // the second contact is 1 deep
	}
}

int main()
{
	TestOverlap();
	TestSavingRules();
	TestPumpUntil();
	TestPicture();
	TestNumberFormat();
	TestSaveRules();
	TestStringUtils();
	TestPatchGuard();
	TestCombatRuleEngine();
	TestPluginRegistryAndCApi();
	TestCustomUiManager();
	TestHotkeyInput();
	TestArmIk();
	TestPathLine();
	std::cout << "[SPF] All C++ offline unit tests passed (14 suites).\n";
	return 0;
}
