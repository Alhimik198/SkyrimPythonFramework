# Dependencies — The Elder Python Scrolls (SPF)

## 1. Build & Runtime Strategy (`/MD` + Static C++ Deps + Two-DLL Preload)

- **CRT Linkage:** `/MD` (`MultiThreadedDLL` / `MultiThreadedDebugDLL`).
  - **Why:** Official Windows CPython 3.13 (`python313.dll`) and `SkyrimSE.exe` both use the dynamic MSVC CRT (`/MD`). Linking with `/MT` would split CRT heaps across C++/pybind11/CPython boundaries.
- **vcpkg Triplet:** `x64-windows-static-md` (`D:\vcpkg\triplets\x64-windows-static-md.cmake`).
  - **Why:** Statically links C++ libraries (`spdlog`, `fmt`, `nlohmann_json`, `DirectXTK`, `imgui`, `CommonLibSSE-NG`) into the DLLs while keeping MSVC CRT dynamic (`/MD`).
- **Two-DLL Split (`SkyrimPythonFramework.dll` -> `SkyrimPythonFrameworkCore.dll`):**
  - **Why:** MSVC `/DELAYLOAD:python313.dll` raises `LNK1194` against `pybind11` due to imported CPython data symbols (`__imp_PyExc_RuntimeError`). Keeping `SkyrimPythonFramework.dll` free of `python313.dll` allows clean `LoadLibraryExW` preloading of `Data/SKSE/Plugins/SkyrimPythonFramework/python/python313.dll` before mapping `SkyrimPythonFrameworkCore.dll`.

## 2. Dependency Inventory

| Dependency | Version / Source | Linkage | Target | Purpose |
|---|---|---|---|---|
| **CommonLibSSE-NG** (`alandtse` fork) | `16.12.0` (`..\donors\CommonLibSSE-NG-alandtse`, `7c27a75`) | Static (`/MD`) | Both DLLs | Skyrim SE 1.5.97 + AE 1.6.x RE structures, Address Library, SKSE interfaces |
| **CPython** | `3.13.5` (`python313.dll` / `python313.lib`) | Preloaded dynamic | Core DLL | Embedded Python interpreter (`PyConfig` PEP 587 initialization) |
| **pybind11** | `3.0.0` (`pybind11::embed`) | Header-only | Core DLL | Embedded `_spf_native` module bindings and `gil_scoped_release` guards |
| **Dear ImGui** | `1.93.0` (`vcpkg x64-windows-static-md`, `dx11` + `win32`) | Static (`/MD`) | Core DLL | Lazy Shift+F5 In-Game Runtime Control Center overlay |
| **spdlog** | `1.17.0#1` (`vcpkg x64-windows-static-md`) | Static (`/MD`) | Both DLLs | SKSE file logging (`SkyrimPythonFramework.log`) |
| **fmt** | `12.2.1` (`vcpkg x64-windows-static-md`) | Static (`/MD`) | Both DLLs | Formatting required by CommonLibSSE-NG and spdlog |
| **nlohmann-json** | `3.12.0#2` (`vcpkg x64-windows-static-md`) | Header-only | Both DLLs + `spf_unit_tests` | Event snapshots, StorageEngine, Papyrus JSON packing, Plugin SDK payloads |
| **DirectXTK** | `2026-05-07#1` (`vcpkg x64-windows-static-md`) | Static (`/MD`) | Transitive | Required transitive dependency of `CommonLibSSE-NG` |
| **rapidcsv** | `9.07` (`vcpkg x64-windows-static-md`) | Header-only | Transitive | Required transitive dependency of `CommonLibSSE-NG` |
| **Ruff / Pyright / pytest / CTest** | External dev tools | Dev-only | Offline QA | Linting, static typing against `.pyi`, Python/C++ unit tests |

## 3. Embedded CPython Layout (`python/` inside plugin Data dir)

For standalone distribution (via `tools/prepare_embedded_python.py` or `tools/package_release.py --embed-python`):
- Extract official Windows `python-3.13.x-embed-amd64.zip` into `Data/SKSE/Plugins/SkyrimPythonFramework/python/`.
- **Remove `python*._pth`**, which packaging helpers do automatically so PEP 587 `PyConfig` mounts `lib/` and `scripts/` cleanly.
