#include "aznora/physics/physics_world.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace aznora::physics {
namespace {

[[nodiscard]] bool finite(const core::Vec3d& value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

[[nodiscard]] double dot(const core::Vec3d& lhs, const core::Vec3d& rhs) noexcept {
    return lhs.x * rhs.x + lhs.y * rhs.y + lhs.z * rhs.z;
}

}  // namespace

PhysicsWorld::PhysicsWorld(core::Vec3d gravity) : gravity_(gravity) {
    if (!finite(gravity_)) {
        throw std::invalid_argument("physics gravity must be finite");
    }
}

BodyId PhysicsWorld::create_body(const BodyDescription& description) {
    if (!finite(description.position) || !finite(description.velocity) ||
        !std::isfinite(description.radius) || description.radius <= 0.0 ||
        !std::isfinite(description.mass) || description.mass < 0.0 ||
        !std::isfinite(description.restitution) ||
        description.restitution < 0.0 || description.restitution > 1.0) {
        throw std::invalid_argument("invalid physics body description");
    }
    if (bodies_.size() >= std::numeric_limits<std::uint32_t>::max()) {
        throw std::overflow_error("physics body identifier space exhausted");
    }

    BodyState state;
    state.id.value = static_cast<std::uint32_t>(bodies_.size() + 1);
    state.position = description.position;
    state.velocity = description.velocity;
    state.radius = description.radius;
    state.mass = description.mass;
    state.restitution = description.restitution;
    if (state.mass == 0.0) {
        state.velocity = {};
    }
    bodies_.push_back(state);
    return state.id;
}

const BodyState* PhysicsWorld::body(BodyId id) const noexcept {
    if (id.value == 0 || id.value > bodies_.size()) {
        return nullptr;
    }
    return &bodies_[id.value - 1];
}

void PhysicsWorld::step(double delta_seconds) {
    if (!std::isfinite(delta_seconds) || delta_seconds <= 0.0) {
        throw std::invalid_argument("physics step must be finite and positive");
    }

    for (auto& state : bodies_) {
        if (state.mass == 0.0) {
            continue;
        }
        state.velocity = state.velocity + gravity_ * delta_seconds;
        state.position = state.position + state.velocity * delta_seconds;
    }

    constexpr double kPenetrationSlop = 1e-6;
    constexpr double kPositionCorrection = 0.8;
    for (std::size_t i = 0; i < bodies_.size(); ++i) {
        auto& a = bodies_[i];
        for (std::size_t j = i + 1; j < bodies_.size(); ++j) {
            auto& b = bodies_[j];
            const double inverse_mass_a = a.mass > 0.0 ? 1.0 / a.mass : 0.0;
            const double inverse_mass_b = b.mass > 0.0 ? 1.0 / b.mass : 0.0;
            const double inverse_mass_sum = inverse_mass_a + inverse_mass_b;
            if (inverse_mass_sum == 0.0) {
                continue;
            }

            const core::Vec3d separation = b.position - a.position;
            const double radius_sum = a.radius + b.radius;
            const double distance_squared = separation.length_sq();
            if (distance_squared >= radius_sum * radius_sum) {
                continue;
            }

            const double distance = std::sqrt(distance_squared);
            const core::Vec3d normal = distance > 1e-12
                ? separation * (1.0 / distance)
                : core::Vec3d{1.0, 0.0, 0.0};
            const double penetration = radius_sum - distance;
            const double correction = std::max(penetration - kPenetrationSlop, 0.0) *
                                      kPositionCorrection / inverse_mass_sum;
            a.position = a.position - normal * (correction * inverse_mass_a);
            b.position = b.position + normal * (correction * inverse_mass_b);

            const core::Vec3d relative_velocity = b.velocity - a.velocity;
            const double velocity_along_normal = dot(relative_velocity, normal);
            if (velocity_along_normal >= 0.0) {
                continue;
            }

            const double restitution = std::min(a.restitution, b.restitution);
            const double impulse_magnitude =
                -(1.0 + restitution) * velocity_along_normal / inverse_mass_sum;
            const core::Vec3d impulse = normal * impulse_magnitude;
            a.velocity = a.velocity - impulse * inverse_mass_a;
            b.velocity = b.velocity + impulse * inverse_mass_b;
        }
    }
}

}  // namespace aznora::physics
