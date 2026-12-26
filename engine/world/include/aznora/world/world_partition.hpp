#pragma once

#include "aznora/core/lwc.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace aznora::world {

struct CellCoord {
    std::int32_t x = 0;
    std::int32_t z = 0;

    [[nodiscard]] constexpr bool operator==(const CellCoord& o) const noexcept {
        return x == o.x && z == o.z;
    }
};

enum class StreamingState : std::uint8_t {
    Unloaded = 0,
    Prefetch = 1,
    Active = 2
};

enum class SimTier : std::uint8_t {
    Tier0Hero = 0,
    Tier1Near = 1,
    Tier2Mid = 2,
    Tier3Statistical = 3
};

struct StreamingRingConfig {
    double active_radius_m = 0.0;
    double prefetch_radius_m = 0.0;
};

struct SimTierRadii {
    double tier0_hero_max = 150.0;
    double tier1_near_max = 400.0;
    double tier2_mid_max = 1200.0;
    double tier3_statistical_max = 12000.0;
};

struct RegionDef {
    std::string id;
    std::string name;
    core::Bounds3d bounds;
    bool always_resident = false;
};

/// 64-bit LWC World Partition manager evaluating streaming hysteresis & 4-tier simulation LOD.
class WorldPartition {
public:
    static WorldPartition load_from_json(const std::filesystem::path& world_partition_path,
                                         const std::filesystem::path& traffic_crowd_path = {});

    [[nodiscard]] CellCoord world_to_cell(const core::Vec3d& pos) const noexcept;
    [[nodiscard]] CellCoord world_to_sector(const core::Vec3d& pos) const noexcept;
    [[nodiscard]] CellCoord world_to_region(const core::Vec3d& pos) const noexcept;

    [[nodiscard]] StreamingState evaluate_cell_streaming(const core::Vec3d& viewer_pos,
                                                         const core::Vec3d& cell_center,
                                                         StreamingState current_state) const noexcept;

    [[nodiscard]] SimTier classify_sim_tier(const core::Vec3d& viewer_pos,
                                            const core::Vec3d& entity_pos) const noexcept;

    [[nodiscard]] const std::string& world_id() const noexcept { return world_id_; }
    [[nodiscard]] int region_size_m() const noexcept { return region_size_m_; }
    [[nodiscard]] int cell_size_m() const noexcept { return cell_size_m_; }
    [[nodiscard]] int sector_size_m() const noexcept { return sector_size_m_; }
    [[nodiscard]] const std::vector<RegionDef>& regions() const noexcept { return regions_; }
    [[nodiscard]] const SimTierRadii& sim_tier_radii() const noexcept { return sim_radii_; }

private:
    std::string world_id_;
    int region_size_m_ = 1024;
    int cell_size_m_ = 128;
    int sector_size_m_ = 32;
    StreamingRingConfig sector_ring_{};
    StreamingRingConfig cell_ring_{};
    double unload_margin_m_ = 64.0;
    SimTierRadii sim_radii_{};
    std::vector<RegionDef> regions_;
};

}  // namespace aznora::world
