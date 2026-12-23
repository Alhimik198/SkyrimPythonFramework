# License Audit — The Elder Python Scrolls (SPF)

SPF is distributed under **GPL-3.0-or-later** (`LICENSE`). Attributions and license texts are in
[THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md); both files ship in the source archive and in
`SKSE/Plugins/SkyrimPythonFramework/` of the release package.

**Correction.** Earlier versions of this audit listed CommonLibSSE-NG (`alandtse`) as MIT. Its
`COPYING.txt` and README say GPL-3.0-or-later (with the exceptions in `EXCEPTIONS.md`), and both SPF
DLLs link it statically, so the released binaries have to be GPL-3 regardless of the NPC code below.

## 1. Linked / Bundled Runtime Components

| Component | License | Compatible with GPL-3 | Action |
|---|---|---|---|
| **CommonLibSSE-NG** (`alandtse`) | GPL-3.0-or-later + exceptions | Yes | SPF itself is GPL-3; ship source |
| **CPython 3.13** | PSF-2.0 | Yes | Ship its `LICENSE.txt` (part of the embeddable zip) |
| **pybind11** (`3.0.0`) | BSD-3-Clause | Yes | Notice |
| **rapidcsv** (`9.07`) | BSD-3-Clause | Yes | Notice |
| **Dear ImGui**, **spdlog**, **fmt**, **nlohmann/json**, **DirectXTK**, **DirectXMath** | MIT | Yes | Notice |

## 2. Ported Code (`NpcControl`, `AnimationEvents`)

| Project | License | Usage |
|---|---|---|
| **PKID** 1.0.3 (destorydream) | GPL-3.0-or-later, no exceptions | Package list edit with snapshot, voice swap |
| **Horde** (Heath Brown) | GPL-3.0-or-later + exceptions | Editor-location home with restore |
| **APMF** (marth) | MIT | Package offer, movement, target pin, combat and action deny, sneak |
| **Payload Interpreter** (d7ry) | MIT | Animation graph event hook |

PKID grants no linking exception, so SPF cannot add one for the combined work.

## 3. Optional Tools

| Component | License | Compatibility Notes |
|---|---|---|
| **Tracy Profiler** | BSD-3-Clause | Compatible; optional opt-in profiling |
| **Catch2** | BSL-1.0 | Compatible; C++ unit tests |

## 4. Conceptual Reference Projects (Not Copied / Not Linked)

| Project | License | Usage in SPF |
|---|---|---|
| **Skyrim Platform** (`skyrim-multiplayer/skymp`) | MIT (with GPLv3/LGPL components in wider skymp repo) | Conceptual study only (event patterns, Hot Reload, Papyrus bridge design). Zero code copied. |
| **PapyrusExtenderSSE** (`powerof3/PapyrusExtenderSSE`) | MIT | Conceptual & Papyrus interoperability reference (`D:\SKSE_dev\donors\PapyrusExtenderSSE`). Optional third-party integration in P2. |
