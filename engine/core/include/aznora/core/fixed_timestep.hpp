#pragma once

#include <algorithm>
#include <cstdint>

namespace aznora::core {

/// Multi-rate deterministic fixed-timestep clock with spiral-of-death clamping.
class FixedTimestepClock {
public:
    explicit FixedTimestepClock(double hz, int max_steps_per_frame = 8) noexcept
        : step_seconds_(1.0 / hz), max_steps_(max_steps_per_frame) {}

    /// Advances accumulator by frame delta and returns how many fixed ticks must execute.
    [[nodiscard]] int advance(double frame_dt_seconds) noexcept {
        const double clamped = std::clamp(frame_dt_seconds, 0.0, 0.25);
        accumulator_ += clamped;
        int steps = 0;
        while (accumulator_ >= step_seconds_ && steps < max_steps_) {
            accumulator_ -= step_seconds_;
            ++steps;
            ++tick_index_;
        }
        if (steps == max_steps_) {
            accumulator_ = 0.0;
        }
        return steps;
    }

    [[nodiscard]] double step_seconds() const noexcept { return step_seconds_; }
    [[nodiscard]] double alpha() const noexcept { return accumulator_ / step_seconds_; }
    [[nodiscard]] std::uint64_t tick_index() const noexcept { return tick_index_; }

private:
    double step_seconds_;
    double accumulator_ = 0.0;
    std::uint64_t tick_index_ = 0;
    int max_steps_;
};

}  // namespace aznora::core
