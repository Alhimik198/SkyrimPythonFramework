from __future__ import annotations

import ast
import json

import pytest

import spf


def test_native_plugins_discovery_invocation_and_stubgen(tmp_path, isolated_spf_runtime) -> None:
    isolated_spf_runtime.native_plugins = [
        {
            "id": "MyHelperExt",
            "version": "2.1.0",
            "commands": [
                {
                    "name": "GetBonus",
                    "doc": "Compute actor bonus score.",
                    "signature_json": json.dumps(
                        {"args": ["actor_id", "tier"], "returns": "object"}
                    ),
                }
            ],
        }
    ]
    isolated_spf_runtime.native_command_handlers[("MyHelperExt", "GetBonus")] = lambda raw: (
        True,
        json.dumps({"bonus": 15, "input": json.loads(raw)}),
    )

    plugins = spf.list_native_plugins()
    assert len(plugins) == 1 and plugins[0].id == "MyHelperExt"

    res = spf.invoke_plugin_command("MyHelperExt", "GetBonus", {"actor_id": 20, "tier": 2})
    assert res["bonus"] == 15 and res["input"]["tier"] == 2

    with pytest.raises(RuntimeError):
        spf.invoke_plugin_command("MyHelperExt", "UnknownCmd", {})

    probes = spf.probe_optional_skyrim_plugins()
    assert {p.name for p in probes} == {"PapyrusExtenderSSE", "PapyrusUtil", "TrueHUD"}

    generated = spf.generate_plugin_stubs(tmp_path / "gen_stubs")
    assert len(generated) == 1 and generated[0].name == "myhelperext.pyi"
    stub_src = generated[0].read_text(encoding="utf-8")
    ast.parse(stub_src)
    assert "def getbonus(actor_id: Any, tier: Any) -> dict[str, Any]:" in stub_src
