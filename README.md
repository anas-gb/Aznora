<div align="center">

# Aznora Engine

**Open-source, AI-native, deterministic C++20 game engine built for seamless open-world sandboxes & dual-aesthetic Action RPGs.**

[![CI](https://github.com/anas-gb/Aznora/actions/workflows/validate.yml/badge.svg)](https://github.com/anas-gb/Aznora/actions/workflows/validate.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)](CMakeLists.txt)
[![Schemas: Draft 2020-12](https://img.shields.io/badge/JSON%20Schema-Draft%202020--12-22D3EE)](schemas/)
[![Zero External Deps](https://img.shields.io/badge/Runtime%20Deps-Zero-10B981)](docs/BUILDING.md)

[Architecture](#-architecture) • [Quick Start](#-quick-start) • [What Works Today](#-what-works-today) • [Benchmarks](#-benchmarks) • [Roadmap](#-roadmap) • [Contributing](CONTRIBUTING.md)

</div>

---

## Why Aznora?

Most "AI game engines" ask an LLM to vomit unverified scripts that break physics, corrupt saves, and collapse past 50 NPCs. **Aznora takes the opposite engineering approach:**

> **AI creates validated Data, Graphs & Assets.**
> **The Compiler cooks them into immutable binary `.aznpak` chunks.**
> **The Deterministic C++20 Data-Oriented Runtime executes zero-allocation hot loops.**

Aznora is architected from Day 1 to scale from **indie squad-based Action RPGs** all the way to **massive seamless open-world sandboxes** (multi-kilometer cities, 10,000+ tiered agents, vehicles, crime/wanted escalation, factions, and dual-aesthetic **Realistic PBR / Anime Cel / Hybrid** rendering) — while keeping authoring safe for both creators and AI pipelines.

If you believe open-world game tech should be fast, deterministic, AI-safe, and open source, **give the repo a ⭐ to support development!**

---

## ✨ What Works Today (`v0.3.0` — Phases 1–3 Complete)

Every system below compiles cleanly with **zero external C++ dependencies** (`ASan + UBSan + -Werror` clean on Linux, MSVC-ready on Windows) and is covered by automated tests:

| Layer | Module | Capabilities |
|---|---|---|
| **Zero-Trust Data Contracts** | [`schemas/`](schemas/) | **19 strict Draft 2020-12 JSON Schemas** covering world partition, cities/biomes, canon lore, characters, melee+ballistics weapons, squad combat, vehicles, traffic/crowds, factions/law, quests, progression, gacha/pity, economy, audio/radio, DLC/save migrations, and Steam export/AI disclosure. |
| **Semantic & Canon Validator** | [`tools/validator/`](tools/validator/) | Offline `$ref` resolution, duplicate ID checks, **Canon Bible dead-NPC contradiction detection**, quest & skill-tree DAG cycle checks, banner rate/pity math, streaming hysteresis, VRAM budgets, playtime estimator, and Steam AI disclosure audit. |
| **Deterministic C++20 Core** | [`engine/core/`](engine/core/) | **64-bit Large World Coordinates (`double`)** + camera-relative `float32` floating origin + `int64` `0.1 mm` fixed-point helpers, portable **Xoshiro256\*\*** RNG, `FrameArena`, multi-rate `FixedTimestepClock`, `JobSystem`, RFC 8259 JSON parser, and content-hashed `HotReloader`. |
| **SoA Sparse-Set ECS** | [`engine/ecs/`](engine/ecs/) | Generational handles (stale-ID safe), contiguous cache-friendly component pools, O(1) create/destroy/swap-remove. |
| **World Partition & Sim LOD** | [`engine/world/`](engine/world/) | `Region → Cell → Sector` spatial grid, distance-based streaming hysteresis (`Active / Prefetch / Unload`), and **4-Tier Simulation LOD** (`Hero / Near / Mid / Statistical`). |
| **Systemic Sandbox & Heat** | [`engine/sandbox/`](engine/sandbox/) | Deferred spatial **Event Bus**, faction standing matrix, witness-gated crime reporting, **GTA-style Wanted/Heat escalation** with dispatch caps, lethal-force flags, and line-of-sight evasion decay. |
| **Combat & Squad Tag-Team** | [`engine/combat/`](engine/combat/) | 60 Hz frame machine (`startup / active / recovery / parry / cancel`), poise/stagger, hitstop, firearm ballistics metadata, squad swap cooldowns + i-frames, and elemental reactions (including **`emp_disable_vehicle`**). |
| **Vehicles & Damage Zones** | [`engine/vehicles/`](engine/vehicles/) | Torque/mass/drag/boost kinematics, wet vs. dry grip scaling, handbrake drift detection, EMP shutdown, multi-seat occupancy, and critical damage-zone destruction. |
| **Gacha & Quest Runtimes** | [`engine/gacha/`](engine/gacha/), [`engine/quest/`](engine/quest/) | Auditable pity engine (soft/hard pity, 50/50 guarantee, `simulate_pulls`) and QuestGraph runtime enforcing prerequisites, items, and canon death invariants. |
| **Reference Open-World Slice** | [`samples/horizon_slice/`](samples/horizon_slice/) | Complete 16 km × 16 km coastal metropolis + squad ARPG dataset exercising **all 19 schemas together**. |

---

## 🏗️ Architecture

```mermaid
flowchart LR
    AI["AI Forge / Creators"] --> V["Zero-Trust Validator<br/>(Draft 2020-12 + Canon + Budgets)"]
    V --> R["Deterministic C++20 Runtime<br/>(64-bit LWC • SoA ECS • JobSystem)"]
    R --> W["World Partition<br/>& 4-Tier Sim LOD"]
    R --> S["Sandbox Event Bus<br/>Factions • Heat • Vehicles"]
    R --> C["60Hz Combat<br/>Squad • Gacha • Quests"]
    R -. "Phase 4+" .-> G["Dual-Aesthetic RHI<br/>Realistic PBR • Anime Cel • Hybrid"]
```

Read the engineering tradeoffs in our ADRs:
- [ADR-0001: 64-Bit Large World Coordinates & Floating Origin](docs/adr/0001-large-world-coordinates.md)
- [ADR-0002: Zero-Trust Data Core & Dual Format Pipeline](docs/adr/0002-zero-trust-data-and-ecs.md)
- [ADR-0003: Seamless World Partition, HLOD & 4-Tier Sim LOD](docs/adr/0003-world-partition-and-sim-lod.md)
- [ADR-0004: Dual-Aesthetic Render Contract & RHI](docs/adr/0004-dual-aesthetic-render-contract.md)

---

## ⚡ Quick Start

### 1. Build & Run the C++20 Runtime (Zero External Dependencies)

Requires **CMake 3.22+** and a **C++20 compiler** (MSVC 2022+, GCC 13+, or Clang 16+).

**Linux / Steam Deck / WSL:**
```bash
git clone https://github.com/anas-gb/Aznora.git
cd Aznora

cmake --preset release
cmake --build --preset release
ctest --preset release

./build/release/aznora_runtime samples/horizon_slice
```

**Windows (Developer PowerShell for VS 2022):**
```powershell
cmake --preset windows-release
cmake --build --preset windows-release
ctest --preset windows-release

.\build\windows-release\Release\aznora_runtime.exe samples\horizon_slice
```

**Package a shareable standalone `.zip`:**
```bash
cpack --config build/release/CPackConfig.cmake -B build/dist
```

See [docs/BUILDING.md](docs/BUILDING.md) for full cross-platform & sanitizer build commands.

### 2. Validate Data & Schemas (Python 3.12+)

```bash
python3 -m venv .venv
source .venv/bin/activate
pip install -r requirements-dev.txt

python -m tools.validator check-schemas
python -m tools.validator validate samples/horizon_slice --report
pytest
```

---

## 📊 Benchmarks

Measured on Linux Release (`g++ 13.3`, single-process headless runtime, [`samples/horizon_slice/`](samples/horizon_slice/)):

| Benchmark | Result |
|---|---|
| `10,000` 64-bit LWC agents × `60` ticks (`60 Hz`) + live 4-Tier Sim LOD classification | **`41.89 ms` total (`0.70 ms / tick`)** — ~4.2% of a 60 FPS frame budget |
| Gacha simulation (`Tempest Overdrive`, `10,000` deterministic pulls) | `5★=159 (featured=101)`, `4★=1189`, `max_pity=84`, `avg_pulls/5★=62.89` |
| Campaign playtime estimate (Python validator vs. C++ runtime) | **`0.712 hrs`** (exact cross-language parity) |
| Distributable ZIP package size (runtime + schemas + sample slice) | **`~135 KB`** |

---

## 🗺️ Roadmap

- [x] **Phase 1 — Foundation & Schemas:** 19 Draft 2020-12 JSON Schemas, semantic/canon/budget validator CLI, `horizon_slice`, ADRs, CI.
- [x] **Phase 2 — Deterministic Core Runtime:** C++20/CMake, 64-bit LWC math, Xoshiro256\*\* RNG, `FrameArena`, `JobSystem`, SoA ECS, JSON parser, `HotReloader`, `WorldPartition`, `BannerEngine`, `QuestRuntime`.
- [x] **Phase 3 — Sandbox, Combat & Vehicles:** Deferred spatial `EventBus`, `FactionLawEngine` (Wanted/Heat), 60 Hz `CombatEngine` (parry/poise/EMP/squad swap), `VehicleSim` (kinematics/drift/damage zones), golden tests.
- [ ] **Phase 4 — Physics & Dual-Aesthetic Renderer:** Double-precision sphere physics, shared PBR / Anime Cel / Hybrid camera-relative render contracts, and budgeted asynchronous HLOD asset loading are implemented. Remaining: Jolt 3D integration, Vulkan/DX12/WebGPU backends, and production render pipelines.
- [ ] **Phase 5 — Living Cities at Scale:** Deterministic lane-graph agents, seeded district road/block generation, elevation-aware biome assignment, manual override protection, configurable sim-LOD promotion budgets, and versioned save migrations are implemented. Remaining: production-scale streaming, zoning/interior generation, and traffic integration.
- [x] **Phase 6 — Cooker & Automated QA Bots:** Deterministic checksummed `.aznpak` cooker/verifier, 100-run quest soak bot, traffic stress bot, and configurable economy projection are implemented.
- [ ] **Phase 7 — Aznora Studio IDE:** Offline schema-gated project listing/editing and validation CLI plus an optional Qt 6 dark-mode desktop frontend are implemented. The Forge panel composes prompts for an external AI provider and only applies returned JSON through schema-gated authoring and project validation. Remaining: built-in AI provider integration.
- [ ] **Phase 8 — Multiplayer, Hub & Steam Export:** Deterministic spatial-interest authority and offline SteamPipe/disclosure draft generation are implemented. Remaining: network transport/Hub service and Steamworks SDK integration.

### Offline authoring, cooking, and QA

```bash
# Schema-gated project workbench
python -m tools.studio samples/horizon_slice list
python -m tools.studio samples/horizon_slice validate

# Optional Qt 6 desktop frontend (built when Qt 6 Widgets is installed)
./build/release/aznora_studio samples/horizon_slice

# Declarative player-save migration
python -m tools.saves migrate old-save.json samples/horizon_slice/config/expansion_pack.json migrated-save.json

# Deterministic binary project package
python -m tools.cooker cook samples/horizon_slice /tmp/horizon.aznpak
python -m tools.cooker verify /tmp/horizon.aznpak

# Phase 6 runtime QA bots (after building)
./build/release/aznora_qa quest-soak samples/horizon_slice 100
./build/release/aznora_qa traffic-stress samples/horizon_slice 10000 600
./build/release/aznora_qa economy-sim samples/horizon_slice 30 25000

# Offline SteamPipe and AI disclosure draft; does not upload or contact Steam
python -m tools.exporter samples/horizon_slice /tmp/horizon.aznpak /tmp/horizon-steam-draft
```

---

## 🤝 Contributing

Contributions are welcome! Check [CONTRIBUTING.md](CONTRIBUTING.md) for setup, CI checks, and PR guidelines. Every PR passes:
1. Draft 2020-12 schema & semantic validation (`pytest`)
2. Linux `ASan + UBSan + -Werror` C++20 tests
3. Windows MSVC Release build & ZIP packaging

## 📄 License

Distributed under the **MIT License**. See [LICENSE](LICENSE) for details.
