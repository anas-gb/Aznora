#pragma once

#include "aznora/core/lwc.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace aznora::world {

enum class CityAgentKind : std::uint8_t {
    Pedestrian,
    Vehicle
};

enum class CitySimTier : std::uint8_t {
    Hero,
    Near,
    Mid,
    Statistical
};

struct CityLane {
    std::string id;
    std::size_t from_node = 0;
    std::size_t to_node = 0;
    double length_m = 0.0;
    double speed_limit_mps = 0.0;
};

struct CityAgent {
    std::uint64_t id = 0;
    CityAgentKind kind = CityAgentKind::Pedestrian;
    CitySimTier tier = CitySimTier::Statistical;
    std::size_t lane_index = 0;
    double distance_on_lane_m = 0.0;
    double speed_mps = 0.0;
    core::Vec3d position{};
};

struct CityTierRadii {
    double hero_max_m = 150.0;
    double near_max_m = 400.0;
    double mid_max_m = 1200.0;
};

struct GeneratedCityBlock {
    std::string id;
    std::string district_id;
    std::string biome_id;
    core::Vec3d center{};
    double height_m = 0.0;
};

struct GeneratedCityRoad {
    std::string id;
    std::string district_id;
    core::Vec3d start{};
    core::Vec3d end{};
    double width_m = 0.0;
};

/// Deterministic road-lane simulation and override-aware city block generation.
class CityRuntime {
public:
    static CityRuntime load_from_json(const std::filesystem::path& city_biome_path);

    [[nodiscard]] std::vector<GeneratedCityBlock> generate_blocks(
        std::uint64_t seed, double spacing_m) const;
    [[nodiscard]] std::vector<GeneratedCityRoad> generate_roads(double spacing_m) const;
    [[nodiscard]] std::uint64_t spawn_agents(CityAgentKind kind, std::size_t count,
                                             std::uint64_t seed);
    void set_promotion_budget(std::size_t budget) noexcept { promotion_budget_ = budget; }
    void set_tier_radii(CityTierRadii radii);
    void set_viewer(core::Vec3d viewer_position);
    void tick(double delta_seconds);

    [[nodiscard]] const std::vector<CityLane>& lanes() const noexcept { return lanes_; }
    [[nodiscard]] const std::vector<CityAgent>& agents() const noexcept { return agents_; }
    [[nodiscard]] std::size_t manual_override_count() const noexcept { return overrides_.size(); }
    [[nodiscard]] std::size_t promotion_budget_per_tick() const noexcept { return promotion_budget_; }

private:
    struct Biome {
        std::string id;
        double min_elevation_m = 0.0;
        double max_elevation_m = 0.0;
    };

    struct District {
        std::string id;
        core::Vec3d center{};
        double radius_m = 0.0;
        double density = 0.0;
        double min_building_height_m = 0.0;
        double max_building_height_m = 0.0;
    };

    struct Override {
        std::string district_id;
        core::Vec3d position{};
    };

    [[nodiscard]] CitySimTier tier_for(const core::Vec3d& position) const noexcept;
    [[nodiscard]] core::Vec3d lane_position(const CityLane& lane, double distance_m) const noexcept;

    std::vector<core::Vec3d> nodes_;
    std::vector<CityLane> lanes_;
    std::vector<std::vector<std::size_t>> outgoing_lanes_;
    std::vector<District> districts_;
    std::vector<Override> overrides_;
    std::vector<Biome> biomes_;
    std::vector<CityAgent> agents_;
    double lane_width_m_ = 3.7;
    core::Vec3d viewer_position_{};
    CityTierRadii tier_radii_{};
    std::size_t promotion_budget_ = 64;
    std::uint64_t next_agent_id_ = 1;
    std::uint64_t tick_index_ = 0;
};

}  // namespace aznora::world
