# ADR-0001: 64-Bit Large World Coordinates & Camera-Relative Floating Origin

- **Status:** Accepted
- **Date:** 2026-12-25

## Context

Standard `float32` world transforms lose sub-millimeter precision beyond ~4–8 km from the origin, producing vertex wobble, Z-fighting, physics jitter, and shadow swimming. An engine capable of seamless GTA-scale open worlds (16–100+ km²) cannot rely on `float32` canonical positions.

## Decision

1. All canonical world positions in schemas, runtime ECS, World Partition coordinates, and Jolt Physics (`JPH_DOUBLE_PRECISION`) use IEEE 754 `float64` (`double`) in meters, supporting worlds well beyond 100 km × 100 km with sub-micrometer precision.
2. Rendering converts every visible transform to **camera-relative `float32`** per frame before GPU upload so shaders remain fast and jitter-free.
3. Optional deterministic replay/networked physics sectors map local cell offsets to `int64` fixed-point units (`1e-4` m / 0.1 mm resolution) to avoid cross-platform floating-point divergence.

## Consequences

- Slight memory increase for canonical transform components (`24 bytes` vs `12 bytes` for position) — negligible relative to geometry, textures, and animation buffers.
- Zero runtime rebasing hitches across seamless world borders.
- Every schema uses `lwc_vec3` (`{x, y, z}` finite numbers representing 64-bit meters).
