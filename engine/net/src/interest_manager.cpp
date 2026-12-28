#include "aznora/net/interest_manager.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

namespace aznora::net {
namespace {

[[nodiscard]] bool finite(const core::Vec3d& position) noexcept {
    return std::isfinite(position.x) && std::isfinite(position.y) && std::isfinite(position.z);
}

}  // namespace

InterestManager::InterestManager(InterestConfig config) : config_(config) {
    if (!std::isfinite(config_.cell_size_m) || config_.cell_size_m <= 0.0 ||
        !std::isfinite(config_.radius_m) || config_.radius_m < 0.0 ||
        config_.radius_m > std::sqrt(std::numeric_limits<double>::max()) ||
        config_.radius_m / config_.cell_size_m > 16.0 ||
        config_.max_entities_per_client == 0) {
        throw std::invalid_argument("invalid spatial-interest configuration");
    }
}

std::size_t InterestManager::CellHash::operator()(const Cell& cell) const noexcept {
    const auto mix = [](std::uint64_t value) {
        value ^= value >> 30;
        value *= 0xBF58476D1CE4E5B9ULL;
        value ^= value >> 27;
        value *= 0x94D049BB133111EBULL;
        return value ^ (value >> 31);
    };
    const auto x = mix(static_cast<std::uint64_t>(cell.x));
    const auto y = mix(static_cast<std::uint64_t>(cell.y));
    const auto z = mix(static_cast<std::uint64_t>(cell.z));
    return static_cast<std::size_t>(x ^ (y << 1) ^ (z << 7));
}

InterestManager::Cell InterestManager::cell_for(const core::Vec3d& position) const {
    if (!finite(position)) {
        throw std::invalid_argument("spatial-interest position must be finite");
    }
    const auto coordinate = [this](double value) {
        const long double cell = std::floor(static_cast<long double>(value) /
                                            static_cast<long double>(config_.cell_size_m));
        if (cell < static_cast<long double>(std::numeric_limits<std::int64_t>::min()) ||
            cell > static_cast<long double>(std::numeric_limits<std::int64_t>::max())) {
            throw std::out_of_range("spatial-interest position exceeds cell coordinate range");
        }
        return static_cast<std::int64_t>(cell);
    };
    return {coordinate(position.x), coordinate(position.y), coordinate(position.z)};
}

void InterestManager::remove_from_cell(EntityId id, const Cell& cell) {
    const auto found = cells_.find(cell);
    if (found == cells_.end()) return;
    auto& ids = found->second;
    ids.erase(std::remove(ids.begin(), ids.end(), id), ids.end());
    if (ids.empty()) cells_.erase(found);
}

void InterestManager::upsert_entity(EntityId id, core::Vec3d position) {
    if (id == 0) {
        throw std::invalid_argument("entity id zero is reserved");
    }
    const Cell new_cell = cell_for(position);
    const auto found = entities_.find(id);
    if (found != entities_.end()) {
        if (found->second.cell == new_cell) {
            found->second.position = position;
            return;
        }
        remove_from_cell(id, found->second.cell);
        found->second = {position, new_cell};
    } else {
        entities_.emplace(id, Entity{position, new_cell});
    }
    cells_[new_cell].push_back(id);
}

bool InterestManager::remove_entity(EntityId id) {
    const auto found = entities_.find(id);
    if (found == entities_.end()) return false;
    remove_from_cell(id, found->second.cell);
    entities_.erase(found);
    return true;
}

InterestDelta InterestManager::update_client(ClientId id, core::Vec3d position) {
    if (id == 0) {
        throw std::invalid_argument("client id zero is reserved");
    }
    const auto center = cell_for(position);
    const core::Vec3d minimum{position.x - config_.radius_m,
                              position.y - config_.radius_m,
                              position.z - config_.radius_m};
    const core::Vec3d maximum{position.x + config_.radius_m,
                              position.y + config_.radius_m,
                              position.z + config_.radius_m};
    const auto min_cell = cell_for(minimum);
    const auto max_cell = cell_for(maximum);
    const auto cell_radius = static_cast<std::int64_t>(
        std::ceil(config_.radius_m / config_.cell_size_m)) + 1;
    std::vector<std::pair<double, EntityId>> candidates;
    const double radius_squared = config_.radius_m * config_.radius_m;

    for (std::int64_t x_offset = -cell_radius; x_offset <= cell_radius; ++x_offset) {
        if ((x_offset < 0 && center.x < std::numeric_limits<std::int64_t>::min() - x_offset) ||
            (x_offset > 0 && center.x > std::numeric_limits<std::int64_t>::max() - x_offset)) continue;
        const auto x = center.x + x_offset;
        if (x < min_cell.x || x > max_cell.x) continue;
        for (std::int64_t y_offset = -cell_radius; y_offset <= cell_radius; ++y_offset) {
            if ((y_offset < 0 && center.y < std::numeric_limits<std::int64_t>::min() - y_offset) ||
                (y_offset > 0 && center.y > std::numeric_limits<std::int64_t>::max() - y_offset)) continue;
            const auto y = center.y + y_offset;
            if (y < min_cell.y || y > max_cell.y) continue;
            for (std::int64_t z_offset = -cell_radius; z_offset <= cell_radius; ++z_offset) {
                if ((z_offset < 0 && center.z < std::numeric_limits<std::int64_t>::min() - z_offset) ||
                    (z_offset > 0 && center.z > std::numeric_limits<std::int64_t>::max() - z_offset)) continue;
                const auto z = center.z + z_offset;
                if (z < min_cell.z || z > max_cell.z) continue;
                const auto cell = cells_.find({x, y, z});
                if (cell == cells_.end()) continue;
                for (const auto entity_id : cell->second) {
                    const auto& entity = entities_.at(entity_id);
                    const auto distance_squared = (entity.position - position).length_sq();
                    if (distance_squared <= radius_squared) {
                        candidates.emplace_back(distance_squared, entity_id);
                    }
                }
            }
        }
    }

    std::sort(candidates.begin(), candidates.end(), [](const auto& lhs, const auto& rhs) {
        if (lhs.first != rhs.first) return lhs.first < rhs.first;
        return lhs.second < rhs.second;
    });
    if (candidates.size() > config_.max_entities_per_client) {
        candidates.resize(config_.max_entities_per_client);
    }

    auto& client = clients_[id];
    client.position = position;
    std::unordered_set<EntityId> next;
    next.reserve(candidates.size());
    for (const auto& candidate : candidates) next.insert(candidate.second);

    InterestDelta delta;
    for (const auto entity_id : next) {
        if (!client.subscribed.contains(entity_id)) delta.entered.push_back(entity_id);
    }
    for (const auto entity_id : client.subscribed) {
        if (!next.contains(entity_id)) delta.exited.push_back(entity_id);
    }
    std::sort(delta.entered.begin(), delta.entered.end());
    std::sort(delta.exited.begin(), delta.exited.end());
    client.subscribed = std::move(next);
    return delta;
}

bool InterestManager::remove_client(ClientId id) {
    return clients_.erase(id) != 0;
}

const std::unordered_set<EntityId>& InterestManager::subscriptions(ClientId id) const {
    const auto found = clients_.find(id);
    if (found == clients_.end()) {
        throw std::out_of_range("unknown spatial-interest client");
    }
    return found->second.subscribed;
}

}  // namespace aznora::net
