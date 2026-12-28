#include "aznora/world/city_runtime.hpp"

#include "aznora/core/json.hpp"
#include "aznora/core/rng.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>

namespace aznora::world {
namespace {

[[nodiscard]] core::Vec3d read_vec3(const core::JsonValue& value) {
    return {value.require("x").as_double(), value.require("y").as_double(),
            value.require("z").as_double()};
}

[[nodiscard]] bool finite(const core::Vec3d& value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

[[nodiscard]] std::uint64_t cell_seed(std::uint64_t seed, std::uint64_t district_hash,
                                      std::int64_t x, std::int64_t z) noexcept {
    std::uint64_t state = seed ^ district_hash ^
                          (static_cast<std::uint64_t>(x) * 0x9E3779B185EBCA87ULL) ^
                          (static_cast<std::uint64_t>(z) * 0xC2B2AE3D27D4EB4FULL);
    return core::splitmix64(state);
}

[[nodiscard]] std::uint64_t hash_text(const std::string& text) noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    for (const unsigned char ch : text) {
        hash ^= ch;
        hash *= 1099511628211ULL;
    }
    return hash;
}

[[nodiscard]] double point_segment_distance_sq(double px, double pz,
                                                double ax, double az,
                                                double bx, double bz) noexcept {
    const double dx = bx - ax;
    const double dz = bz - az;
    const double length_squared = dx * dx + dz * dz;
    const double t = length_squared > 0.0
        ? std::clamp(((px - ax) * dx + (pz - az) * dz) / length_squared, 0.0, 1.0)
        : 0.0;
    const double nearest_x = ax + t * dx;
    const double nearest_z = az + t * dz;
    const double offset_x = px - nearest_x;
    const double offset_z = pz - nearest_z;
    return offset_x * offset_x + offset_z * offset_z;
}

}  // namespace

CityRuntime CityRuntime::load_from_json(const std::filesystem::path& city_biome_path) {
    const auto document = core::load_json_file(city_biome_path);
    CityRuntime city;

    for (const auto& biome : document.require("biomes").as_array()) {
        const auto biome_id = biome.require_string("id");
        const auto& elevation_range = biome.require("elevation_range_m").as_array();
        if (biome_id.empty() || elevation_range.size() != 2) {
            throw std::invalid_argument("city biome requires an id and two elevation bounds");
        }
        const double min_elevation = elevation_range[0].as_double();
        const double max_elevation = elevation_range[1].as_double();
        if (!std::isfinite(min_elevation) || !std::isfinite(max_elevation) ||
            min_elevation > max_elevation) {
            throw std::invalid_argument("city biome elevation range is invalid");
        }
        city.biomes_.push_back({biome_id, min_elevation, max_elevation});
    }

    for (const auto& district_json : document.require("districts").as_array()) {
        District district;
        district.id = district_json.require_string("id");
        district.center = read_vec3(district_json.require("center"));
        district.radius_m = district_json.require_double("radius_m");
        district.density = district_json.require_double("block_density");
        const auto& heights = district_json.require("building_height_range_m").as_array();
        if (heights.size() != 2) {
            throw std::invalid_argument("district building_height_range_m must have two values");
        }
        district.min_building_height_m = heights[0].as_double();
        district.max_building_height_m = heights[1].as_double();
        if (district.id.empty() || !finite(district.center) ||
            !std::isfinite(district.radius_m) || district.radius_m <= 0.0 ||
            district.radius_m > std::sqrt(std::numeric_limits<double>::max()) ||
            !std::isfinite(district.density) || district.density < 0.0 || district.density > 1.0 ||
            !std::isfinite(district.min_building_height_m) ||
            !std::isfinite(district.max_building_height_m) ||
            district.min_building_height_m < 0.0 ||
            district.max_building_height_m < district.min_building_height_m) {
            throw std::invalid_argument("invalid city district definition");
        }
        city.districts_.push_back(std::move(district));
    }

    for (const auto& lock : document.require("override_locks").as_array()) {
        city.overrides_.push_back(
            {lock.require_string("district_id"), read_vec3(lock.require("position"))});
        if (!finite(city.overrides_.back().position)) {
            throw std::invalid_argument("city override position must be finite");
        }
    }

    const auto& road_network = document.require("road_network");
    city.lane_width_m_ = road_network.require_double("lane_width_m");
    if (!std::isfinite(city.lane_width_m_) || city.lane_width_m_ <= 0.0 ||
        city.lane_width_m_ > 100.0 || city.biomes_.empty()) {
        throw std::invalid_argument("city biome requires valid lane width and at least one biome");
    }
    const auto& arterials = road_network.require("arterials").as_array();
    for (const auto& arterial : arterials) {
        const auto road_id = arterial.require_string("id");
        const double speed_limit = arterial.require_double("speed_limit_kmh") / 3.6;
        if (road_id.empty() || !std::isfinite(speed_limit) || speed_limit <= 0.0 ||
            speed_limit > 300.0) {
            throw std::invalid_argument("invalid arterial road definition");
        }
        const bool bidirectional = arterial.require_bool("bidirectional");
        std::vector<std::size_t> road_nodes;
        for (const auto& point : arterial.require("control_points").as_array()) {
            const auto position = read_vec3(point);
            if (!finite(position)) {
                throw std::invalid_argument("road control point must be finite");
            }
            road_nodes.push_back(city.nodes_.size());
            city.nodes_.push_back(position);
            city.outgoing_lanes_.emplace_back();
        }

        const auto& road_json = arterial.require("control_points").as_array();
        if (road_json.size() < 2) {
            throw std::invalid_argument("arterial road requires at least two control points");
        }
        for (std::size_t i = 0; i + 1 < road_nodes.size(); ++i) {
            const auto add_lane = [&](std::size_t from, std::size_t to, std::string suffix) {
                const double length = (city.nodes_[to] - city.nodes_[from]).length();
                if (!std::isfinite(length) || length < 1.0) {
                    throw std::invalid_argument("road segment must have distinct control points");
                }
                const auto lane_index = city.lanes_.size();
                city.lanes_.push_back({road_id + "_" + std::to_string(i) + suffix,
                                       from, to, length, speed_limit});
                city.outgoing_lanes_[from].push_back(lane_index);
            };
            add_lane(road_nodes[i], road_nodes[i + 1], "_fwd");
            if (bidirectional) {
                add_lane(road_nodes[i + 1], road_nodes[i], "_rev");
            }
        }
    }

    if (city.districts_.empty() || city.lanes_.empty() || city.biomes_.empty()) {
        throw std::invalid_argument("city biome must define districts, biomes, and arterial lanes");
    }
    return city;
}

std::vector<GeneratedCityBlock> CityRuntime::generate_blocks(std::uint64_t seed,
                                                              double spacing_m) const {
    if (!std::isfinite(spacing_m) || spacing_m <= 0.0 ||
        spacing_m > std::sqrt(std::numeric_limits<double>::max())) {
        throw std::invalid_argument("city block spacing must be finite and positive");
    }

    constexpr std::uint64_t kMaxCandidateBlocks = 1'000'000;
    std::uint64_t candidates = 0;
    std::vector<GeneratedCityBlock> blocks;
    for (const auto& district : districts_) {
        const double first_x = std::ceil((district.center.x - district.radius_m) / spacing_m);
        const double last_x = std::floor((district.center.x + district.radius_m) / spacing_m);
        const double first_z = std::ceil((district.center.z - district.radius_m) / spacing_m);
        const double last_z = std::floor((district.center.z + district.radius_m) / spacing_m);
        if (!std::isfinite(first_x) || !std::isfinite(last_x) ||
            !std::isfinite(first_z) || !std::isfinite(last_z) ||
            first_x < static_cast<double>(std::numeric_limits<std::int32_t>::min()) ||
            last_x > static_cast<double>(std::numeric_limits<std::int32_t>::max()) ||
            first_z < static_cast<double>(std::numeric_limits<std::int32_t>::min()) ||
            last_z > static_cast<double>(std::numeric_limits<std::int32_t>::max())) {
            throw std::invalid_argument("city block grid exceeds supported coordinates");
        }
        const auto min_x = static_cast<std::int64_t>(first_x);
        const auto max_x = static_cast<std::int64_t>(last_x);
        const auto min_z = static_cast<std::int64_t>(first_z);
        const auto max_z = static_cast<std::int64_t>(last_z);
        if (max_x < min_x || max_z < min_z) continue;
        const auto width = static_cast<std::uint64_t>(max_x - min_x + 1);
        const auto depth = static_cast<std::uint64_t>(max_z - min_z + 1);
        if (width > kMaxCandidateBlocks || depth > kMaxCandidateBlocks ||
            width * depth > kMaxCandidateBlocks - candidates) {
            throw std::length_error("city generation exceeds candidate block limit");
        }
        candidates += width * depth;
        const auto district_hash = hash_text(district.id);
        for (auto x = min_x; x <= max_x; ++x) {
            for (auto z = min_z; z <= max_z; ++z) {
                const double world_x = static_cast<double>(x) * spacing_m;
                const double world_z = static_cast<double>(z) * spacing_m;
                const double dx = world_x - district.center.x;
                const double dz = world_z - district.center.z;
                if (dx * dx + dz * dz > district.radius_m * district.radius_m) {
                    continue;
                }

                const core::Vec3d position{world_x, district.center.y, world_z};
                const double lock_radius_squared = spacing_m * spacing_m * 0.75 * 0.75;
                const bool overlaps_lock = std::any_of(
                    overrides_.begin(), overrides_.end(), [&](const Override& lock) {
                        return lock.district_id == district.id &&
                               position.horizontal_distance_sq(lock.position) <= lock_radius_squared;
                    });
                if (overlaps_lock) {
                    continue;
                }

                core::DeterministicRng rng(cell_seed(seed, district_hash, x, z));
                if (rng.next_unit_double() >= district.density) {
                    continue;
                }
                const double height = district.min_building_height_m +
                    rng.next_unit_double() *
                    (district.max_building_height_m - district.min_building_height_m);
                std::size_t matching_count = 0;
                for (std::size_t biome_index = 0; biome_index < biomes_.size(); ++biome_index) {
                    if (position.y >= biomes_[biome_index].min_elevation_m &&
                        position.y <= biomes_[biome_index].max_elevation_m) {
                        ++matching_count;
                    }
                }
                std::size_t biome_index = 0;
                if (matching_count != 0) {
                    auto match = rng.next_bounded(static_cast<std::uint64_t>(matching_count));
                    for (std::size_t candidate = 0; candidate < biomes_.size(); ++candidate) {
                        if (position.y >= biomes_[candidate].min_elevation_m &&
                            position.y <= biomes_[candidate].max_elevation_m) {
                            if (match == 0) {
                                biome_index = candidate;
                                break;
                            }
                            --match;
                        }
                    }
                } else {
                    double nearest_distance = std::numeric_limits<double>::infinity();
                    for (std::size_t candidate = 0; candidate < biomes_.size(); ++candidate) {
                        const auto& biome = biomes_[candidate];
                        const double distance = position.y < biome.min_elevation_m
                            ? biome.min_elevation_m - position.y
                            : position.y - biome.max_elevation_m;
                        if (distance < nearest_distance) {
                            nearest_distance = distance;
                            biome_index = candidate;
                        }
                    }
                }
                blocks.push_back({district.id + "_" + std::to_string(x) + "_" + std::to_string(z),
                                  district.id, biomes_[biome_index].id, position, height});
            }
        }
    }
    return blocks;
}

std::vector<GeneratedCityRoad> CityRuntime::generate_roads(double spacing_m) const {
    if (!std::isfinite(spacing_m) || spacing_m <= lane_width_m_ ||
        spacing_m > std::sqrt(std::numeric_limits<double>::max())) {
        throw std::invalid_argument("procedural road spacing must be finite and wider than a lane");
    }

    constexpr std::uint64_t kMaxRoadCandidates = 1'000'000;
    std::uint64_t candidates = 0;
    std::vector<GeneratedCityRoad> roads;
    for (const auto& district : districts_) {
        const double first_x = std::ceil((district.center.x - district.radius_m) / spacing_m);
        const double last_x = std::floor((district.center.x + district.radius_m) / spacing_m);
        const double first_z = std::ceil((district.center.z - district.radius_m) / spacing_m);
        const double last_z = std::floor((district.center.z + district.radius_m) / spacing_m);
        if (!std::isfinite(first_x) || !std::isfinite(last_x) ||
            !std::isfinite(first_z) || !std::isfinite(last_z) ||
            first_x < static_cast<double>(std::numeric_limits<std::int32_t>::min()) ||
            last_x > static_cast<double>(std::numeric_limits<std::int32_t>::max()) ||
            first_z < static_cast<double>(std::numeric_limits<std::int32_t>::min()) ||
            last_z > static_cast<double>(std::numeric_limits<std::int32_t>::max())) {
            throw std::invalid_argument("procedural road grid exceeds supported coordinates");
        }
        const auto min_x = static_cast<std::int64_t>(first_x);
        const auto max_x = static_cast<std::int64_t>(last_x);
        const auto min_z = static_cast<std::int64_t>(first_z);
        const auto max_z = static_cast<std::int64_t>(last_z);
        if (max_x < min_x || max_z < min_z) continue;

        const auto width = static_cast<std::uint64_t>(max_x - min_x + 1);
        const auto depth = static_cast<std::uint64_t>(max_z - min_z + 1);
        if (width > kMaxRoadCandidates || depth > kMaxRoadCandidates ||
            width * depth > kMaxRoadCandidates - candidates) {
            throw std::length_error("procedural road generation exceeds candidate limit");
        }
        candidates += width * depth;

        const double radius_squared = district.radius_m * district.radius_m;
        const double lock_clearance = std::max(8.0, lane_width_m_ * 2.0);
        const double lock_clearance_squared = lock_clearance * lock_clearance;
        const auto point_is_valid = [&](double x, double z) {
            const double dx = x - district.center.x;
            const double dz = z - district.center.z;
            if (dx * dx + dz * dz > radius_squared) return false;
            return std::none_of(overrides_.begin(), overrides_.end(), [&](const Override& lock) {
                return lock.district_id == district.id &&
                       (x - lock.position.x) * (x - lock.position.x) +
                       (z - lock.position.z) * (z - lock.position.z) <
                           lock_clearance_squared;
            });
        };
        const auto segment_is_clear = [&](double ax, double az, double bx, double bz) {
            return std::none_of(overrides_.begin(), overrides_.end(), [&](const Override& lock) {
                return lock.district_id == district.id &&
                       point_segment_distance_sq(lock.position.x, lock.position.z,
                                                 ax, az, bx, bz) < lock_clearance_squared;
            });
        };

        for (auto x = min_x; x <= max_x; ++x) {
            for (auto z = min_z; z <= max_z; ++z) {
                const double world_x = static_cast<double>(x) * spacing_m;
                const double world_z = static_cast<double>(z) * spacing_m;
                if (!point_is_valid(world_x, world_z)) continue;
                const core::Vec3d start{world_x, district.center.y, world_z};

                const double east_x = world_x + spacing_m;
                const double east_z = world_z;
                if (point_is_valid(east_x, east_z) &&
                    segment_is_clear(world_x, world_z, east_x, east_z)) {
                    roads.push_back({district.id + "_road_e_" + std::to_string(x) + "_" +
                                         std::to_string(z),
                                     district.id, start,
                                     {east_x, district.center.y, east_z}, lane_width_m_});
                }

                const double north_x = world_x;
                const double north_z = world_z + spacing_m;
                if (point_is_valid(north_x, north_z) &&
                    segment_is_clear(world_x, world_z, north_x, north_z)) {
                    roads.push_back({district.id + "_road_n_" + std::to_string(x) + "_" +
                                         std::to_string(z),
                                     district.id, start,
                                     {north_x, district.center.y, north_z}, lane_width_m_});
                }
            }
        }
    }
    return roads;
}

std::uint64_t CityRuntime::spawn_agents(CityAgentKind kind, std::size_t count,
                                        std::uint64_t seed) {
    if (lanes_.empty() && count != 0) {
        throw std::logic_error("cannot spawn city agents without lane data");
    }
    constexpr std::size_t kMaxCityAgents = 1'000'000;
    if (count > kMaxCityAgents - std::min(agents_.size(), kMaxCityAgents)) {
        throw std::length_error("city agent count exceeds the one-million-agent runtime limit");
    }
    if (count > std::numeric_limits<std::uint64_t>::max() - next_agent_id_) {
        throw std::overflow_error("city agent identifier space exhausted");
    }

    core::DeterministicRng rng(seed);
    const auto first_id = next_agent_id_;
    for (std::size_t i = 0; i < count; ++i) {
        const auto lane_index = static_cast<std::size_t>(rng.next_bounded(lanes_.size()));
        const auto& lane = lanes_[lane_index];
        const double speed = kind == CityAgentKind::Pedestrian
            ? 1.0 + rng.next_unit_double() * 1.2
            : lane.speed_limit_mps * (0.35 + rng.next_unit_double() * 0.45);
        const double distance = rng.next_unit_double() * lane.length_m;
        const auto id = next_agent_id_++;
        agents_.push_back({id, kind, CitySimTier::Statistical, lane_index, distance,
                           speed, lane_position(lane, distance)});
    }
    return first_id;
}

void CityRuntime::tick(double delta_seconds) {
    if (!std::isfinite(delta_seconds) || delta_seconds <= 0.0 || delta_seconds > 1.0) {
        throw std::invalid_argument("city simulation step must be in (0, 1] seconds");
    }

    std::size_t promotions = 0;
    for (auto& agent : agents_) {
        const auto previous_tier = agent.tier;
        agent.distance_on_lane_m += agent.speed_mps * delta_seconds;
        while (agent.distance_on_lane_m >= lanes_[agent.lane_index].length_m) {
            agent.distance_on_lane_m -= lanes_[agent.lane_index].length_m;
            const auto node = lanes_[agent.lane_index].to_node;
            const auto& choices = outgoing_lanes_[node];
            if (choices.empty()) {
                agent.distance_on_lane_m = lanes_[agent.lane_index].length_m;
                break;
            }
            const auto selected = static_cast<std::size_t>(
                (agent.id + tick_index_) % static_cast<std::uint64_t>(choices.size()));
            agent.lane_index = choices[selected];
        }
        agent.position = lane_position(lanes_[agent.lane_index], agent.distance_on_lane_m);
        agent.tier = tier_for(agent.position);
        if (agent.tier < previous_tier) {
            if (promotions >= promotion_budget_) {
                agent.tier = previous_tier;
            } else {
                ++promotions;
            }
        }
    }
    ++tick_index_;
}

void CityRuntime::set_tier_radii(CityTierRadii radii) {
    if (!std::isfinite(radii.hero_max_m) || !std::isfinite(radii.near_max_m) ||
        !std::isfinite(radii.mid_max_m) || radii.hero_max_m < 0.0 ||
        radii.mid_max_m > std::sqrt(std::numeric_limits<double>::max()) ||
        radii.near_max_m <= radii.hero_max_m || radii.mid_max_m <= radii.near_max_m) {
        throw std::invalid_argument("city simulation tier radii must be finite and strictly increasing");
    }
    tier_radii_ = radii;
}

void CityRuntime::set_viewer(core::Vec3d viewer_position) {
    if (!finite(viewer_position)) {
        throw std::invalid_argument("city viewer position must be finite");
    }
    viewer_position_ = viewer_position;
}

CitySimTier CityRuntime::tier_for(const core::Vec3d& position) const noexcept {
    const auto distance_squared = position.horizontal_distance_sq(viewer_position_);
    if (distance_squared <= tier_radii_.hero_max_m * tier_radii_.hero_max_m) return CitySimTier::Hero;
    if (distance_squared <= tier_radii_.near_max_m * tier_radii_.near_max_m) return CitySimTier::Near;
    if (distance_squared <= tier_radii_.mid_max_m * tier_radii_.mid_max_m) return CitySimTier::Mid;
    return CitySimTier::Statistical;
}

core::Vec3d CityRuntime::lane_position(const CityLane& lane, double distance_m) const noexcept {
    const auto& from = nodes_[lane.from_node];
    const auto& to = nodes_[lane.to_node];
    const double fraction = std::clamp(distance_m / lane.length_m, 0.0, 1.0);
    return from + (to - from) * fraction;
}

}  // namespace aznora::world
