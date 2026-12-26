#pragma once

#include "aznora/core/hash.hpp"
#include "aznora/core/lwc.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace aznora::sandbox {

/// Typed, spatialized world event emitted by combat, vehicles, AI, or missions.
struct SystemicEvent {
    std::string event_type;
    core::StringId type_id = 0;
    std::string source_id;
    core::Vec3d position{};
    double radius_m = 0.0;
    bool has_witness = false;
    double timestamp_s = 0.0;
    double response_multiplier = 1.0;
};

/// Deferred deterministic event bus: publish during ticks, flush once per barrier.
class EventBus {
public:
    using Listener = std::function<void(const SystemicEvent&)>;

    void subscribe(Listener listener) {
        listeners_.push_back(std::move(listener));
    }

    void publish(SystemicEvent event) {
        event.type_id = core::make_string_id(event.event_type);
        queue_.push_back(std::move(event));
    }

    /// Dispatches all queued events in FIFO deterministic order and clears the queue.
    std::size_t flush() {
        const std::size_t count = queue_.size();
        for (std::size_t i = 0; i < count; ++i) {
            const SystemicEvent ev = queue_[i];
            for (const auto& listener : listeners_) {
                if (listener) listener(ev);
            }
        }
        queue_.erase(queue_.begin(), queue_.begin() + static_cast<std::ptrdiff_t>(count));
        return count;
    }

    [[nodiscard]] std::size_t pending_count() const noexcept { return queue_.size(); }

private:
    std::vector<Listener> listeners_;
    std::vector<SystemicEvent> queue_;
};

}  // namespace aznora::sandbox
