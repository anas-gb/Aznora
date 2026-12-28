#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <future>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

namespace aznora::render {

enum class HlodState : std::uint8_t {
    Queued,
    Loading,
    Resident,
    Failed
};

struct HlodRequest {
    std::string cell_id;
    double importance = 0.0;
    std::size_t estimated_bytes = 0;
};

/// Budgeted background HLOD asset loader; renderer-thread uploads remain caller-owned.
class AsyncHlodStreamer {
public:
    /// The callback runs concurrently on worker threads and must be thread-safe.
    using Loader = std::function<bool(const std::string&)>;

    explicit AsyncHlodStreamer(
        Loader loader,
        std::size_t resident_memory_budget = std::numeric_limits<std::size_t>::max());
    ~AsyncHlodStreamer();

    AsyncHlodStreamer(const AsyncHlodStreamer&) = delete;
    AsyncHlodStreamer& operator=(const AsyncHlodStreamer&) = delete;

    /// Queues or reprioritizes a cell. Loading and resident cells are left untouched.
    bool request(HlodRequest request);
    /// Starts highest-priority queued work that fits both budgets.
    [[nodiscard]] std::size_t dispatch(std::size_t byte_budget, std::size_t max_concurrent);
    /// Collects completed worker results and returns the number of state changes.
    [[nodiscard]] std::size_t poll();
    bool unload(const std::string& cell_id);

    [[nodiscard]] HlodState state(const std::string& cell_id) const;
    [[nodiscard]] std::size_t pending_count() const noexcept;
    [[nodiscard]] std::size_t loading_count() const noexcept { return futures_.size(); }
    [[nodiscard]] std::size_t resident_bytes() const noexcept { return resident_bytes_; }
    [[nodiscard]] std::size_t reserved_bytes() const noexcept { return reserved_bytes_; }
    [[nodiscard]] std::size_t resident_memory_budget() const noexcept { return resident_memory_budget_; }

private:
    struct QueuedRequest {
        HlodRequest request;
        std::uint64_t sequence = 0;
    };

    struct CellRecord {
        HlodState state = HlodState::Queued;
        QueuedRequest queued;
        std::size_t estimated_bytes = 0;
    };

    struct LoadTask {
        std::string cell_id;
        std::size_t reserved_bytes = 0;
        std::future<bool> result;
    };

    Loader loader_;
    std::size_t resident_memory_budget_ = 0;
    std::size_t resident_bytes_ = 0;
    std::size_t reserved_bytes_ = 0;
    std::unordered_map<std::string, CellRecord> cells_;
    std::vector<LoadTask> futures_;
    std::uint64_t next_sequence_ = 0;
};

}  // namespace aznora::render
