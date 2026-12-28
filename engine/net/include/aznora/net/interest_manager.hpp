#pragma once

#include "aznora/core/lwc.hpp"

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace aznora::net {

using EntityId = std::uint64_t;
using ClientId = std::uint64_t;

struct InterestConfig {
    double cell_size_m = 128.0;
    double radius_m = 512.0;
    std::size_t max_entities_per_client = 256;
};

struct InterestDelta {
    std::vector<EntityId> entered;
    std::vector<EntityId> exited;
};

/// Deterministic spatial-interest authority for selecting replicated entities per client.
class InterestManager {
public:
    explicit InterestManager(InterestConfig config = {});

    void upsert_entity(EntityId id, core::Vec3d position);
    bool remove_entity(EntityId id);
    [[nodiscard]] InterestDelta update_client(ClientId id, core::Vec3d position);
    bool remove_client(ClientId id);

    [[nodiscard]] std::size_t entity_count() const noexcept { return entities_.size(); }
    [[nodiscard]] std::size_t client_count() const noexcept { return clients_.size(); }
    [[nodiscard]] const std::unordered_set<EntityId>& subscriptions(ClientId id) const;

private:
    struct Cell {
        std::int64_t x = 0;
        std::int64_t y = 0;
        std::int64_t z = 0;

        [[nodiscard]] bool operator==(const Cell& other) const noexcept {
            return x == other.x && y == other.y && z == other.z;
        }
    };

    struct CellHash {
        [[nodiscard]] std::size_t operator()(const Cell& cell) const noexcept;
    };

    struct Entity {
        core::Vec3d position{};
        Cell cell{};
    };

    struct Client {
        core::Vec3d position{};
        std::unordered_set<EntityId> subscribed;
    };

    [[nodiscard]] Cell cell_for(const core::Vec3d& position) const;
    void remove_from_cell(EntityId id, const Cell& cell);

    InterestConfig config_;
    std::unordered_map<Cell, std::vector<EntityId>, CellHash> cells_;
    std::unordered_map<EntityId, Entity> entities_;
    std::unordered_map<ClientId, Client> clients_;
};

}  // namespace aznora::net
