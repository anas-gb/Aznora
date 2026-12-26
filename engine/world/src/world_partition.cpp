#include "aznora/world/world_partition.hpp"
#include "aznora/core/json.hpp"

#include <cmath>
#include <stdexcept>

namespace aznora::world {

namespace {

core::Vec3d read_vec3(const core::JsonValue& v) {
    return {
        v.require_double("x"),
        v.require_double("y"),
        v.require_double("z")
    };
}

}  // namespace

WorldPartition WorldPartition::load_from_json(const std::filesystem::path& world_partition_path,
                                                const std::filesystem::path& traffic_crowd_path) {
    const auto doc = core::load_json_file(world_partition_path);
    WorldPartition wp;
    wp.world_id_ = doc.require_string("id");

    const auto& grid = doc.require("grid");
    wp.region_size_m_ = static_cast<int>(grid.require_i64("region_size_m"));
    wp.cell_size_m_ = static_cast<int>(grid.require_i64("cell_size_m"));
    wp.sector_size_m_ = static_cast<int>(grid.require_i64("sector_size_m"));
    if (wp.sector_size_m_ <= 0 || wp.cell_size_m_ <= wp.sector_size_m_ || wp.region_size_m_ <= wp.cell_size_m_) {
        throw std::runtime_error("Invalid WorldPartition grid ordering");
    }

    const auto& rings = doc.require("streaming_rings_m");
    const auto& sec = rings.require("sector");
    const auto& cell = rings.require("cell");
    wp.sector_ring_ = {sec.require_double("active_radius_m"), sec.require_double("prefetch_radius_m")};
    wp.cell_ring_ = {cell.require_double("active_radius_m"), cell.require_double("prefetch_radius_m")};
    wp.unload_margin_m_ = rings.require_double("unload_margin_m");

    for (const auto& r : doc.require("regions").as_array()) {
        RegionDef def;
        def.id = r.require_string("id");
        def.name = r.require_string("name");
        const auto& b = r.require("bounds");
        def.bounds.min = read_vec3(b.require("min"));
        def.bounds.max = read_vec3(b.require("max"));
        if (const auto* ar = r.find("always_resident")) {
            def.always_resident = ar->as_bool();
        }
        wp.regions_.push_back(std::move(def));
    }

    if (!traffic_crowd_path.empty()) {
        const auto tc = core::load_json_file(traffic_crowd_path);
        const auto& sr = tc.require("sim_tier_radii_m");
        wp.sim_radii_.tier0_hero_max = sr.require_double("tier0_hero_max");
        wp.sim_radii_.tier1_near_max = sr.require_double("tier1_near_max");
        wp.sim_radii_.tier2_mid_max = sr.require_double("tier2_mid_max");
        wp.sim_radii_.tier3_statistical_max = sr.require_double("tier3_statistical_max");
    }

    return wp;
}

CellCoord WorldPartition::world_to_cell(const core::Vec3d& pos) const noexcept {
    const double s = static_cast<double>(cell_size_m_);
    return {
        static_cast<std::int32_t>(std::floor(pos.x / s)),
        static_cast<std::int32_t>(std::floor(pos.z / s))
    };
}

CellCoord WorldPartition::world_to_sector(const core::Vec3d& pos) const noexcept {
    const double s = static_cast<double>(sector_size_m_);
    return {
        static_cast<std::int32_t>(std::floor(pos.x / s)),
        static_cast<std::int32_t>(std::floor(pos.z / s))
    };
}

CellCoord WorldPartition::world_to_region(const core::Vec3d& pos) const noexcept {
    const double s = static_cast<double>(region_size_m_);
    return {
        static_cast<std::int32_t>(std::floor(pos.x / s)),
        static_cast<std::int32_t>(std::floor(pos.z / s))
    };
}

StreamingState WorldPartition::evaluate_cell_streaming(const core::Vec3d& viewer_pos,
                                                       const core::Vec3d& cell_center,
                                                       StreamingState current_state) const noexcept {
    const double dist = viewer_pos.horizontal_distance(cell_center);
    if (dist <= cell_ring_.active_radius_m) {
        return StreamingState::Active;
    }
    if (dist <= cell_ring_.prefetch_radius_m) {
        return current_state == StreamingState::Active && dist <= cell_ring_.active_radius_m + unload_margin_m_
                   ? StreamingState::Active
                   : StreamingState::Prefetch;
    }
    if (current_state != StreamingState::Unloaded && dist <= cell_ring_.prefetch_radius_m + unload_margin_m_) {
        return StreamingState::Prefetch;
    }
    return StreamingState::Unloaded;
}

SimTier WorldPartition::classify_sim_tier(const core::Vec3d& viewer_pos,
                                          const core::Vec3d& entity_pos) const noexcept {
    const double dist = viewer_pos.horizontal_distance(entity_pos);
    if (dist <= sim_radii_.tier0_hero_max) return SimTier::Tier0Hero;
    if (dist <= sim_radii_.tier1_near_max) return SimTier::Tier1Near;
    if (dist <= sim_radii_.tier2_mid_max) return SimTier::Tier2Mid;
    return SimTier::Tier3Statistical;
}

}  // namespace aznora::world
