# Building Aznora Engine on Your PC (Windows / Linux / macOS)

Aznora Engine Phase 2 has **zero external dependencies** — only **CMake 3.22+** and a **C++20 compiler** (Visual Studio 2022 MSVC on Windows, GCC 13+ / Clang 16+ on Linux, or AppleClang on macOS).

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

# Create distributable zip package
cpack --config build/release/CPackConfig.cmake
```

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
