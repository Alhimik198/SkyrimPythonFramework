"""Puts the menu mockup together into one page: python tools/menu_mockup/build.py

model.js describes the menu as src/UI draws it; texts come from lang/ru.json.
The page saves menu_layout.json: what was changed, and the whole new layout.
"""

import json
from pathlib import Path

HERE = Path(__file__).parent


def main() -> None:
    strings = json.loads((HERE.parents[1] / "lang" / "ru.json").read_text(encoding="utf-8"))[
        "strings"
    ]
    words = json.dumps({k: v for k, v in strings.items() if v}, ensure_ascii=False).replace(
        "</", "<\\/"
    )
    page = (HERE / "page.html").read_text(encoding="utf-8")
    page = page.replace("%CSS%", (HERE / "editor.css").read_text(encoding="utf-8"))
    page = page.replace("%RU%", words).replace(
        "%MODEL%", (HERE / "model.js").read_text(encoding="utf-8")
    )
    page = page.replace("%EDITOR%", (HERE / "editor.js").read_text(encoding="utf-8"))
    out = HERE / "menu_mockup.html"
    out.write_text(page, encoding="utf-8", newline="\n")
    print(out)


if __name__ == "__main__":
    main()
