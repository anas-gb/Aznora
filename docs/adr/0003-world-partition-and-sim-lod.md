# ADR-0003: Seamless World Partition, HLOD & 4-Tier Simulation LOD

- **Status:** Accepted
- **Date:** 2026-12-25

## Context

A living open-world metropolis with dense traffic, pedestrians, interiors, and long sightlines cannot simulate or render every entity at full fidelity simultaneously across both PC Ultra and Steam Deck targets.

## Decision

1. **Spatial Hierarchy:** `Region` (default 1024 m) → `Cell` (default 128 m) → `Sector` (default 32 m). Every level must strictly divide its parent.
2. **Streaming Hysteresis:** Every load ring enforces `prefetch_radius > active_radius > unload_margin` (with `unload_radius >= active_radius`) to prevent thrashing at cell boundaries.
3. **4-Tier Simulation LOD:**
   - **Tier 0 (Hero/Active):** Full ECS, skeletal IK, ragdoll, combat hitboxes, full AI/perception.
   - **Tier 1 (Near):** Simplified kinematics, GPU-instanced skinning, steering avoidance.
   - **Tier 2 (Mid):** Lane/sidewalk spline graph movement, HLOD/impostor meshes.
   - **Tier 3 (Off-Screen Statistical):** Pure data schedule/economy simulation with persistent entity identity.
4. **Manual Override Locks:** Procedural generation (`city_biome.schema.json`) respects pinned GUID locks so non-destructive regeneration never destroys creator-curated blocks or interiors.

## Consequences

- Scales to 10,000+ persistent agents and multi-kilometer skylines while respecting Steam Deck RAM/VRAM ceilings defined in `quality_tiers.schema.json`.
