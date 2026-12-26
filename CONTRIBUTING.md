# Contributing to Aznora Engine

Thank you for helping build **Aznora Engine**! Every pull request should keep the engine fast, deterministic, warning-free, and strictly validated.

## Core Rule

> **AI creates validated Data, Graphs & Assets.**
> **The Deterministic C++20 Engine runs the Game.**

Never merge unvalidated runtime logic, arbitrary AI code injection, or breaking schema changes without updating the matching Draft 2020-12 schema, semantic validator, tests, and ADRs.

## Development Workflow

1. **Fork & branch** from `main` (e.g., `feat/vehicle-buoyancy`, `fix/quest-cycle-check`).
2. **Validate schemas & sample data:**
   ```bash
   python3 -m venv .venv
   source .venv/bin/activate
   pip install -r requirements-dev.txt
   python -m tools.validator check-schemas
   python -m tools.validator validate samples/horizon_slice --report
   pytest
   ```
3. **Build & test C++20 with sanitizers enabled (Linux/macOS):**
   ```bash
   cmake --preset sanitizers
   cmake --build --preset sanitizers
   ctest --preset sanitizers
   ```
4. **Windows MSVC check:**
   ```powershell
   cmake --preset windows-release
   cmake --build --preset windows-release
   ctest --preset windows-release
   ```
5. **Open a Pull Request** explaining *what* changed, *why*, and linking any relevant ADR in `docs/adr/`.

## What We Love Seeing
- Clean zero-dependency C++20 modules with tight tests.
- New negative fixtures in `tests/schemas/` proving our validator catches real edge cases.
- Performance benchmarks for open-world scaling (10,000+ agents, streaming cells, zero-alloc ticks).
- Architecture Decision Records (`docs/adr/`) for major engine tradeoffs.
