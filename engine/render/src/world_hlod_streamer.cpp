#include "aznora/render/world_hlod_streamer.hpp"

#include <cmath>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace aznora::render {

WorldHlodStreamer::WorldHlodStreamer(const world::WorldPartition& world,
                                     AsyncHlodStreamer::Loader loader,
                                     std::size_t resident_memory_budget)
    : world_(&world), assets_(std::move(loader), resident_memory_budget) {}

void WorldHlodStreamer::update(const core::Vec3d& viewer_position,
                               const std::vector<HlodCellInput>& cells) {
    if (!std::isfinite(viewer_position.x) || !std::isfinite(viewer_position.y) ||
        !std::isfinite(viewer_position.z)) {
        throw std::invalid_argument("HLOD viewer position must be finite");
    }
    std::unordered_set<std::string> seen;
    seen.reserve(cells.size());
    for (const auto& cell : cells) {
        if (cell.cell_id.empty() || cell.estimated_bytes == 0 ||
            !std::isfinite(cell.center.x) || !std::isfinite(cell.center.y) ||
            !std::isfinite(cell.center.z) || !seen.insert(cell.cell_id).second) {
            throw std::invalid_argument("invalid or duplicate world HLOD cell");
        }

        auto [record, inserted] = cells_.try_emplace(cell.cell_id);
        const auto old_state = inserted ? world::StreamingState::Unloaded : record->second.streaming;
        const auto next_state =
            world_->evaluate_cell_streaming(viewer_position, cell.center, old_state);
        record->second = {cell.center, next_state};

        if (next_state == world::StreamingState::Unloaded) {
            unload_if_safe(cell.cell_id);
            continue;
        }

        const double distance = viewer_position.horizontal_distance(cell.center);
        const double importance = (next_state == world::StreamingState::Active ? 2.0 : 1.0) /
                                  (1.0 + distance);
        (void)assets_.request({cell.cell_id, importance, cell.estimated_bytes});
    }

    for (auto& [cell_id, record] : cells_) {
        if (seen.contains(cell_id)) continue;
        record.streaming = world::StreamingState::Unloaded;
        unload_if_safe(cell_id);
    }
}

std::size_t WorldHlodStreamer::poll() {
    const auto changed = assets_.poll();
    for (const auto& [cell_id, record] : cells_) {
        if (record.streaming == world::StreamingState::Unloaded) {
            unload_if_safe(cell_id);
        }
    }
    return changed;
}

world::StreamingState WorldHlodStreamer::streaming_state(const std::string& cell_id) const {
    const auto found = cells_.find(cell_id);
    if (found == cells_.end()) {
        throw std::out_of_range("unknown world HLOD cell");
    }
    return found->second.streaming;
}

HlodState WorldHlodStreamer::hlod_state(const std::string& cell_id) const {
    return assets_.state(cell_id);
}

void WorldHlodStreamer::unload_if_safe(const std::string& cell_id) {
    try {
        if (assets_.state(cell_id) != HlodState::Loading) {
            (void)assets_.unload(cell_id);
        }
    } catch (const std::out_of_range&) {
    }
}

}  // namespace aznora::render
