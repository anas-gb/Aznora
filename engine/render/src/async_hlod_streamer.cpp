#include "aznora/render/async_hlod_streamer.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace aznora::render {

AsyncHlodStreamer::AsyncHlodStreamer(Loader loader, std::size_t resident_memory_budget)
    : loader_(std::move(loader)), resident_memory_budget_(resident_memory_budget) {
    if (!loader_) {
        throw std::invalid_argument("HLOD streamer requires a loader callback");
    }
    if (resident_memory_budget_ == 0) {
        throw std::invalid_argument("HLOD resident-memory budget must be positive");
    }
}

AsyncHlodStreamer::~AsyncHlodStreamer() {
    for (auto& task : futures_) {
        if (task.result.valid()) task.result.wait();
    }
}

bool AsyncHlodStreamer::request(HlodRequest request_data) {
    if (request_data.cell_id.empty() || !std::isfinite(request_data.importance) ||
        request_data.importance < 0.0 || request_data.estimated_bytes == 0) {
        throw std::invalid_argument("invalid HLOD request");
    }
    const auto found = cells_.find(request_data.cell_id);
    if (found != cells_.end()) {
        if (found->second.state == HlodState::Failed) {
            if (next_sequence_ == std::numeric_limits<std::uint64_t>::max()) {
                throw std::overflow_error("HLOD request sequence exhausted");
            }
            found->second.state = HlodState::Queued;
            found->second.queued = {std::move(request_data), next_sequence_++};
            found->second.estimated_bytes = 0;
            return true;
        }
        if (found->second.state != HlodState::Queued) return false;
        found->second.queued.request.importance =
            std::max(found->second.queued.request.importance, request_data.importance);
        found->second.queued.request.estimated_bytes = request_data.estimated_bytes;
        return true;
    }
    if (next_sequence_ == std::numeric_limits<std::uint64_t>::max()) {
        throw std::overflow_error("HLOD request sequence exhausted");
    }
    const auto cell_id = request_data.cell_id;
    const auto estimated_bytes = request_data.estimated_bytes;
    cells_.emplace(cell_id, CellRecord{
        HlodState::Queued, {std::move(request_data), next_sequence_++}, estimated_bytes});
    return true;
}

std::size_t AsyncHlodStreamer::dispatch(std::size_t byte_budget,
                                        std::size_t max_concurrent) {
    if (max_concurrent == 0) {
        throw std::invalid_argument("HLOD concurrency budget must be positive");
    }
    std::vector<std::pair<std::string, QueuedRequest*>> queued;
    for (auto& [cell_id, record] : cells_) {
        if (record.state == HlodState::Queued) {
            queued.emplace_back(cell_id, &record.queued);
        }
    }
    std::sort(queued.begin(), queued.end(), [](const auto& lhs, const auto& rhs) {
        if (lhs.second->request.importance != rhs.second->request.importance) {
            return lhs.second->request.importance > rhs.second->request.importance;
        }
        return lhs.second->sequence < rhs.second->sequence;
    });

    const std::size_t available_workers =
        max_concurrent > futures_.size() ? max_concurrent - futures_.size() : 0;
    const std::size_t task_count = std::min(available_workers, queued.size());
    const auto occupied_bytes = resident_bytes_ + reserved_bytes_;
    const auto remaining_memory = resident_memory_budget_ - occupied_bytes;
    const auto dispatch_budget = std::min(byte_budget, remaining_memory);
    std::size_t used_bytes = 0;
    std::size_t started = 0;
    for (const auto& [cell_id, queued_request] : queued) {
        if (started >= task_count) break;
        const auto bytes = queued_request->request.estimated_bytes;
        if (bytes > dispatch_budget - used_bytes) continue;
        auto task = std::async(std::launch::async, loader_, cell_id);
        futures_.push_back({cell_id, bytes, std::move(task)});
        cells_.at(cell_id).state = HlodState::Loading;
        reserved_bytes_ += bytes;
        used_bytes += bytes;
        ++started;
    }
    return started;
}

std::size_t AsyncHlodStreamer::poll() {
    std::size_t changed = 0;
    auto task = futures_.begin();
    while (task != futures_.end()) {
        if (task->result.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            ++task;
            continue;
        }
        bool loaded = false;
        try {
            loaded = task->result.get();
        } catch (...) {
            loaded = false;
        }
        const auto record = cells_.find(task->cell_id);
        reserved_bytes_ -= task->reserved_bytes;
        if (record != cells_.end() && record->second.state == HlodState::Loading) {
            record->second.state = loaded ? HlodState::Resident : HlodState::Failed;
            record->second.estimated_bytes = loaded ? task->reserved_bytes : 0;
            if (loaded) resident_bytes_ += task->reserved_bytes;
            ++changed;
        }
        task = futures_.erase(task);
    }
    return changed;
}

bool AsyncHlodStreamer::unload(const std::string& cell_id) {
    const auto found = cells_.find(cell_id);
    if (found == cells_.end() || found->second.state == HlodState::Loading) return false;
    if (found->second.state == HlodState::Resident) {
        resident_bytes_ -= found->second.estimated_bytes;
    }
    cells_.erase(found);
    return true;
}

HlodState AsyncHlodStreamer::state(const std::string& cell_id) const {
    const auto found = cells_.find(cell_id);
    if (found == cells_.end()) {
        throw std::out_of_range("unknown HLOD cell");
    }
    return found->second.state;
}

std::size_t AsyncHlodStreamer::pending_count() const noexcept {
    return static_cast<std::size_t>(std::count_if(
        cells_.begin(), cells_.end(), [](const auto& entry) {
            return entry.second.state == HlodState::Queued;
        }));
}

}  // namespace aznora::render
