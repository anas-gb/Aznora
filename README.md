# Aznora Engine

> **Core Architectural Invariant**
> **AI creates validated Data, Graphs & Assets.**
> **The Compiler cooks them into immutable binary `.aznpak` chunks.**
> **The Deterministic C++20 Data-Oriented Runtime executes zero-allocation hot loops.**

Aznora Engine is an AI-native, deterministic, open-world-capable game engine and ecosystem built to fuse Roblox-level accessibility with AAA open-world scale (seamless multi-kilometer streaming, 10,000+ tiered agents, vehicles, systemic law/faction simulation, and dual-aesthetic **Realistic PBR / Anime Cel / Hybrid** rendering) alongside live-service / gacha Action RPG systems.

## Current Phase: Phase 1 — Foundation, Schemas & Semantic Validation

This repository currently implements the **Aznora v2.0 Data Contract Suite** — the zero-trust boundary that every AI Forge prompt, Qt 6 Studio edit, and expansion pack must pass before entering the C++20 runtime:

- **19 JSON Schema Draft 2020-12 contracts** under [`schemas/`](schemas/) covering core project config, 64-bit World Partition streaming, procedural city/biomes, canon bible, characters, weapons/ballistics/frame data, squad combat, vehicles, 4-tier traffic/crowd simulation, systemic law/factions, quest graphs, progression/awakening, gacha/pity banners, economy, quality tiers, audio/localization/radio, expansion packs/save migrations, and Steam export/AI disclosure.
- **Zero-trust validator CLI** under [`tools/validator/`](tools/validator/) enforcing:
  1. Draft 2020-12 meta-schema integrity
  2. Strict structural conformance (`additionalProperties: false`)
  3. Cross-file semantic reference resolution
  4. Domain invariants (timeline/canon death contradictions, DAG cycles, banner probability sums, weapon frame windows, streaming hysteresis, quality tier ordering, vehicle kinematics sanity)
  5. Campaign playtime estimation & Steam AI disclosure provenance summary
- **Reference vertical slice** under [`samples/horizon_slice/`](samples/horizon_slice/) exercising *every* schema together in a cohesive dual-aesthetic coastal metropolis + live-service ARPG dataset.
- **Architecture Decision Records (ADRs)** under [`docs/adr/`](docs/adr/) locking in the AAA open-world foundations.
- **Automated positive & negative conformance suite** under [`tests/schemas/`](tests/schemas/).

## Quick Start

```bash
python3 -m venv .venv
source .venv/bin/activate
pip install -r requirements-dev.txt

# Validate the reference slice and print full engineering report
python -m tools.validator validate samples/horizon_slice --report

# Validate all schemas against Draft 2020-12 meta-schema
python -m tools.validator check-schemas

# Run positive + negative conformance tests
pytest -v
```

## Roadmap Gates

- **Phase 1 (Current):** Monorepo, 19 JSON Schemas, semantic/canon/budget validator, `horizon_slice`, tests, ADRs, CI.
- **Phase 2:** C++20/CMake Core (`engine/core`, SoA ECS, fiber job system, 64-bit LWC math, JSON loader & hot-reloader, gacha/quest runtime).
- **Phase 3:** Jolt Physics 3D (`DOUBLE_PRECISION`), combat frame machine, squad swap, vehicle dynamics, systemic event bus & wanted/heat engine.
- **Phase 4:** GPU-driven RHI (`Vulkan` / `DX12` / `WebGPU`), floating origin camera, World Partition streaming, Realistic / Anime / Hybrid pipelines.
- **Phase 5:** 4-Tier Crowd & Traffic simulation (10k+ agents), procedural city/road/biome generator with override locks, save migration engine.
- **Phase 6:** Binary `.aznpak` cooker, HLOD baker, Quest Soak Bot (100×), Traffic Stress Bot, Economy Simulator.
- **Phase 7:** Qt 6 Aznora Studio IDE + strict schema-gated AI Forge pipeline.
- **Phase 8:** Spatial-interest multiplayer authority, Aznora Hub streaming client, Steamworks SDK exporter.

## License

Copyright (c) 2026 Aznora Project. All rights reserved.
