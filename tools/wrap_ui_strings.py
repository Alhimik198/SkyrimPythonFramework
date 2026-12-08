"""One-off helper: wrap visible ImGui string literals in ControlCenter.cpp with T(...)."""

import re
import sys
from pathlib import Path

LIT = r'"(?:[^"\\]|\\.)*"'
FIRST = (
    "Text|TextUnformatted|Button|SmallButton|Checkbox|BeginTabItem|CollapsingHeader|"
    "TableSetupColumn|SetTooltip|TextDisabled|BulletText|Selectable|MenuItem|SeparatorText|"
    "TextWrapped|RadioButton|BeginMenu|LabelText|InputText|InputInt|InputFloat|SliderFloat|"
    "SliderInt|DragFloat|DragInt|ColorEdit4|ArrowButton|InputTextMultiline"
)


def visible(lit: str) -> bool:
    body = lit[1:-1]
    if body.startswith("##") or "\\0" in body:
        return False
    body = re.sub(r"%[-+ #0]*\d*(?:\.\d+)?(?:ll|l|z|h)?[a-zA-Z%]", "", body.split("##")[0])
    return re.search(r"[A-Za-z]", body) is not None


def wrap(m: re.Match) -> str:
    lit = m.group(2)
    return m.group(1) + (f"T({lit})" if visible(lit) else lit)


src = Path(sys.argv[1])
s = src.read_text(encoding="utf-8")
s = re.sub(rf"(ImGui::(?:{FIRST})\(\s*)({LIT})", wrap, s)
s = re.sub(rf"(ImGui::TextColored\((?:[^();]|\([^()]*\))*?,\s*)({LIT})", wrap, s)
s = re.sub(rf"(ImGui::InputTextWithHint\(\s*{LIT},\s*)({LIT})", wrap, s)
src.write_text(s, encoding="utf-8")
