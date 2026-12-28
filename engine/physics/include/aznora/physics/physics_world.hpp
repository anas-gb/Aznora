#pragma once

#include "aznora/core/lwc.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace aznora::physics {

struct BodyId {
    std::uint32_t value = 0;

    [[nodiscard]] constexpr bool operator==(const BodyId& other) const noexcept {
        return value == other.value;
    }
};

struct BodyDescription {
    core::Vec3d position{};
    core::Vec3d velocity{};
    double radius = 0.5;
    double mass = 0.0;
    double restitution = 0.0;
};

struct BodyState {
    BodyId id{};
    core::Vec3d position{};
    core::Vec3d velocity{};
    double radius = 0.5;
    double mass = 0.0;
    double restitution = 0.0;
};

/// Dependency-free sphere-body prototype using canonical double-precision world coordinates.
class PhysicsWorld {
public:
    explicit PhysicsWorld(core::Vec3d gravity = {0.0, -9.81, 0.0});

    /// A zero-mass body is static; positive mass bodies are integrated and collide dynamically.
    [[nodiscard]] BodyId create_body(const BodyDescription& description);
    [[nodiscard]] const BodyState* body(BodyId id) const noexcept;
    [[nodiscard]] std::size_t body_count() const noexcept { return bodies_.size(); }

    /// Advances gravity, positions, and sphere-sphere contacts by one caller-controlled step.
    void step(double delta_seconds);

private:
    core::Vec3d gravity_;
    std::vector<BodyState> bodies_;
};

}  // namespace aznora::physics
