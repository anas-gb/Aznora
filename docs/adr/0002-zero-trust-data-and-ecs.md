# ADR-0002: Zero-Trust Data-Oriented Core & Dual Format Pipeline

- **Status:** Accepted
- **Date:** 2026-12-25

## Context

Allowing AI systems to emit arbitrary runtime code introduces crashes, non-determinism, security vulnerabilities, and untestable edge cases. Meanwhile, parsing huge human-readable JSON trees directly inside live gameplay loops stalls open-world streaming.

## Decision

1. **Authoring Format:** Strictly typed JSON conforming to Draft 2020-12 schemas with `additionalProperties: false`, semantic cross-reference verification, and AI provenance tracking (`author_type`, `generator`, `reviewed`).
2. **Runtime Format (Phase 6+):** Ahead-of-time cooker compiles validated JSON + glTF + audio into immutable, mmap-able binary `.aznb` / `.aznpak` chunks indexed by hashed 64-bit IDs.
3. **Simulation Core:** C++20 SoA Archetype ECS + work-stealing fiber job system running fixed-timestep multi-rate ticks (`60 Hz` combat/physics, `30 Hz` vehicles/near AI, `1–10 Hz` macro world/traffic/economy) with zero heap allocations inside hot ticks.

## Consequences

- AI Forge iterations remain fast, readable, diffable, and completely safe.
- Runtime achieves deterministic replays, instant hot-reloading during Studio dev, and zero-copy streaming in shipping builds.
