#pragma once

#include "aznora/core/lwc.hpp"
#include "aznora/render/async_hlod_streamer.hpp"
#include "aznora/world/world_partition.hpp"

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

namespace aznora::render {

struct HlodCellInput {
    std::string cell_id;
    core::Vec3d center{};
    std::size_t estimated_bytes = 0;
};

/// Couples world-partition cell hysteresis to budgeted asynchronous HLOD requests.
class WorldHlodStreamer {
public:
    WorldHlodStreamer(const world::WorldPartition& world, AsyncHlodStreamer::Loader loader,
                      std::size_t resident_memory_budget);

    void update(const core::Vec3d& viewer_position, const std::vector<HlodCellInput>& cells);
    [[nodiscard]] std::size_t dispatch(std::size_t byte_budget, std::size_t max_concurrent) {
        return assets_.dispatch(byte_budget, max_concurrent);
    }
    [[nodiscard]] std::size_t poll();

    [[nodiscard]] world::StreamingState streaming_state(const std::string& cell_id) const;
    [[nodiscard]] HlodState hlod_state(const std::string& cell_id) const;
    [[nodiscard]] std::size_t resident_bytes() const noexcept { return assets_.resident_bytes(); }

private:
    struct CellRecord {
        core::Vec3d center{};
        world::StreamingState streaming = world::StreamingState::Unloaded;
    };

    void unload_if_safe(const std::string& cell_id);

    const world::WorldPartition* world_;
    AsyncHlodStreamer assets_;
    std::unordered_map<std::string, CellRecord> cells_;
};

}  // namespace aznora::render
