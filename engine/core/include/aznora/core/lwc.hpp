#pragma once

#include <cmath>
#include <cstdint>

namespace aznora::core {

/// Camera-relative float32 vector sent to shaders (zero jitter regardless of world distance).
struct Vec3f {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

/// 64-bit Large World Coordinate vector in meters (supports 100+ km² worlds with sub-micron precision).
struct Vec3d {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    [[nodiscard]] constexpr Vec3d operator+(const Vec3d& o) const noexcept {
        return {x + o.x, y + o.y, z + o.z};
    }
    [[nodiscard]] constexpr Vec3d operator-(const Vec3d& o) const noexcept {
        return {x - o.x, y - o.y, z - o.z};
    }
    [[nodiscard]] constexpr Vec3d operator*(double s) const noexcept {
        return {x * s, y * s, z * s};
    }
    [[nodiscard]] double length_sq() const noexcept {
        return x * x + y * y + z * z;
    }
    [[nodiscard]] double length() const noexcept {
        return std::sqrt(length_sq());
    }
    [[nodiscard]] double horizontal_distance_sq(const Vec3d& o) const noexcept {
        const double dx = x - o.x;
        const double dz = z - o.z;
        return dx * dx + dz * dz;
    }
    [[nodiscard]] double horizontal_distance(const Vec3d& o) const noexcept {
        return std::sqrt(horizontal_distance_sq(o));
    }
};

struct EulerDeg {
    double pitch = 0.0;
    double yaw = 0.0;
    double roll = 0.0;
};

struct LwcTransform {
    Vec3d position{};
    EulerDeg rotation_deg{};
    Vec3d scale{1.0, 1.0, 1.0};
};

struct Bounds3d {
    Vec3d min{};
    Vec3d max{};

    [[nodiscard]] constexpr bool contains(const Vec3d& p) const noexcept {
        return p.x >= min.x && p.x <= max.x &&
               p.y >= min.y && p.y <= max.y &&
               p.z >= min.z && p.z <= max.z;
    }
};

/// Fixed-point 0.1 mm resolution (10,000 units per meter) for deterministic networked sectors.
constexpr double kFixedUnitsPerMeter = 10000.0;

struct FixedVec3i64 {
    std::int64_t x = 0;
    std::int64_t y = 0;
    std::int64_t z = 0;
};

[[nodiscard]] inline FixedVec3i64 to_fixed_0_1mm(const Vec3d& p) noexcept {
    return {
        static_cast<std::int64_t>(std::llround(p.x * kFixedUnitsPerMeter)),
        static_cast<std::int64_t>(std::llround(p.y * kFixedUnitsPerMeter)),
        static_cast<std::int64_t>(std::llround(p.z * kFixedUnitsPerMeter)),
    };
}

[[nodiscard]] inline Vec3d from_fixed_0_1mm(const FixedVec3i64& f) noexcept {
    return {
        static_cast<double>(f.x) / kFixedUnitsPerMeter,
        static_cast<double>(f.y) / kFixedUnitsPerMeter,
        static_cast<double>(f.z) / kFixedUnitsPerMeter,
    };
}

/// Converts canonical 64-bit world position into camera-relative float32 render space.
[[nodiscard]] constexpr Vec3f to_render_relative(const Vec3d& world_pos, const Vec3d& camera_origin) noexcept {
    return {
        static_cast<float>(world_pos.x - camera_origin.x),
        static_cast<float>(world_pos.y - camera_origin.y),
        static_cast<float>(world_pos.z - camera_origin.z),
    };
}

}  // namespace aznora::core
