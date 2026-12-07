# License Audit — The Elder Python Scrolls (SPF)

All runtime dependencies, dev tools, and conceptual reference repositories have been audited for license compatibility with an MIT-licensed SPF distribution.

## 1. Linked / Bundled Runtime Components

| Component | License | Commercial / Distribution Terms | Action Required |
|---|---|---|---|
| **The Elder Python Scrolls** | MIT | Permissive | Include `LICENSE` |
| **CommonLibSSE-NG** (`alandtse`) | MIT | Permissive | Retain MIT notice in source/binary attributions |
| **CPython 3.13** | PSF-2.0 | Permissive; compatible with GPL/MIT/proprietary | Include PSF-2.0 attribution if redistributing `python313.dll` + `python313.zip` |
| **pybind11** (`3.0.0`) | BSD-3-Clause | Permissive; no binary advertisement clause | Include copyright notice in `THIRD_PARTY_LICENSES` when packaging |
| **spdlog** (`1.17.0`) | MIT | Permissive | Include copyright notice |
| **fmt** (`12.2.1`) | MIT | Permissive | Include copyright notice |
| **nlohmann/json** (`3.12.0`) | MIT | Permissive | Include copyright notice |
| **DirectXTK** | MIT | Permissive | Include copyright notice |
| **DirectXMath** | MIT | Permissive | Include copyright notice |
| **rapidcsv** (`9.07`) | BSD-3-Clause | Permissive | Include copyright notice |

## 2. Planned Future Dependencies (P1–P3)

| Component | License | Compatibility Notes |
|---|---|---|
| **Dear ImGui** | MIT | Compatible; planned for P1 Runtime Control Center |
| **Tracy Profiler** | BSD-3-Clause | Compatible; optional opt-in profiling |
| **Catch2** | BSL-1.0 | Compatible; C++ unit tests |

## 3. Conceptual Reference Projects (Not Copied / Not Linked)

| Project | License | Usage in SPF |
|---|---|---|
| **Skyrim Platform** (`skyrim-multiplayer/skymp`) | MIT (with GPLv3/LGPL components in wider skymp repo) | Conceptual study only (event patterns, Hot Reload, Papyrus bridge design). Zero code copied. |
| **PapyrusExtenderSSE** (`powerof3/PapyrusExtenderSSE`) | MIT | Conceptual & Papyrus interoperability reference (`D:\SKSE_dev\donors\PapyrusExtenderSSE`). Optional third-party integration in P2. |
