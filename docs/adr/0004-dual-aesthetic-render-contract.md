# ADR-0004: Dual-Aesthetic Render Contract & Cross-Platform RHI

- **Status:** Accepted
- **Date:** 2026-12-25

## Context

Creators want to switch between **Realistic PBR**, **Anime Cel/Toon**, and **Hybrid** visuals without maintaining three separate asset libraries, animation timelines, or combat hitbox tables.

## Decision

1. Geometry, skeletons, sockets, animations, and combat frame data follow one shared glTF 2.0 contract independent of `style_mode`.
2. A single GPU-driven RHI (`Vulkan` primary for Linux/Windows/Steam Deck, `DX12` native Windows, `WebGPU` lightweight/preview) selects between Realistic PBR, Anime Cel/Rim/Outline, and Hybrid composite passes via `style_mode`.
3. Material definitions declare optional per-style override parameters (e.g., PBR roughness/wetness maps vs toon ramp thresholds/outline width) without altering collision or hitboxes.

## Consequences

- Zero gameplay desync when swapping aesthetics mid-frame.
- Steam Deck compatibility is validated continuously through explicit quality-tier budgets.
