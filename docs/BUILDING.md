# Building Aznora Engine on Your PC (Windows / Linux / macOS)

The headless Aznora engine and offline tooling have **zero external C++ dependencies** — only **CMake 3.22+** and a **C++20 compiler** (Visual Studio 2022 MSVC on Windows, GCC 13+ / Clang 16+ on Linux, or AppleClang on macOS). The Python validator, cooker, save migrator, project authoring tools, and export drafter use the dependencies in `requirements-dev.txt`.

The optional `aznora_studio` desktop target is built when Qt 6 Widgets is available at configure time. Its Forge panel prepares prompts for an external AI provider; applying a suggested JSON document always goes through the schema-gated authoring CLI.

## 1. Windows (Visual Studio 2022+ — Build Distributable ZIP for Others)

Open **Developer PowerShell for VS 2022** inside the `Aznora` repo:

```powershell
cmake --preset windows-release
cmake --build --preset windows-release
ctest --preset windows-release
```

Package a standalone `.zip` you can share with others:

```powershell
cpack --config build/windows-release/CPackConfig.cmake
```

Run the engine against the reference vertical slice:

```powershell
.\build\windows-release\Release\aznora_runtime.exe samples\horizon_slice
```

## 2. Linux / Steam Deck / WSL

```bash
cmake --preset release
cmake --build --preset release
ctest --preset release
./build/release/aznora_runtime samples/horizon_slice
./build/release/aznora_qa quest-soak samples/horizon_slice 100
./build/release/aznora_qa traffic-stress samples/horizon_slice 10000 600
./build/release/aznora_qa economy-sim samples/horizon_slice 30 25000

# Create distributable zip package
cpack --config build/release/CPackConfig.cmake
```

Cook and verify a binary project package, then draft offline Steam export metadata:

```bash
python -m tools.cooker cook samples/horizon_slice /tmp/horizon.aznpak
python -m tools.cooker verify /tmp/horizon.aznpak
python -m tools.exporter samples/horizon_slice /tmp/horizon.aznpak /tmp/horizon-steam-draft
```

The export command only creates local draft files; it does not connect to Steamworks or publish a build.

## 3. Developer Sanitizer Build (ASan + UBSan + Warnings-as-Errors)

```bash
cmake --preset sanitizers
cmake --build --preset sanitizers
ctest --preset sanitizers
```

## 4. Schema & Data Validation (Phase 1)

```bash
python3 -m venv .venv
source .venv/bin/activate
pip install -r requirements-dev.txt
python -m tools.validator check-schemas
python -m tools.validator validate samples/horizon_slice --report
pytest
```
