#pragma once

#include "aznora/core/lwc.hpp"

#include <cmath>

namespace aznora::render {

enum class StyleMode {
    RealisticPbr,
    AnimeCel,
    Hybrid
};

/// Optional shared-asset material controls consumed by the selected visual style.
struct MaterialStyleOverrides {
    double pbr_roughness = 1.0;
    double toon_ramp_threshold = 0.5;
    double outline_width_pixels = 1.0;

    [[nodiscard]] bool is_valid() const noexcept {
        return std::isfinite(pbr_roughness) && pbr_roughness >= 0.0 && pbr_roughness <= 1.0 &&
               std::isfinite(toon_ramp_threshold) &&
               toon_ramp_threshold >= 0.0 && toon_ramp_threshold <= 1.0 &&
               std::isfinite(outline_width_pixels) && outline_width_pixels >= 0.0;
    }
};

/// Camera-relative packet shared by future Vulkan, Direct3D 12, and WebGPU backends.
struct RenderInstance {
    core::Vec3f position{};
    core::Vec3f rotation_degrees{};
    core::Vec3f scale{1.0f, 1.0f, 1.0f};
    StyleMode style = StyleMode::RealisticPbr;
    MaterialStyleOverrides material{};
};

struct PipelineSelection {
    bool pbr_pass = false;
    bool anime_cel_pass = false;
    float pbr_weight = 0.0f;
    float anime_cel_weight = 0.0f;
    float outline_width_pixels = 0.0f;
};

[[nodiscard]] inline PipelineSelection select_pipeline(
    StyleMode style, const MaterialStyleOverrides& material) noexcept {
    switch (style) {
        case StyleMode::RealisticPbr:
            return {true, false, 1.0f, 0.0f, 0.0f};
        case StyleMode::AnimeCel:
            return {false, true, 0.0f, 1.0f,
                    static_cast<float>(material.outline_width_pixels)};
        case StyleMode::Hybrid:
            return {true, true, 0.5f, 0.5f,
                    static_cast<float>(material.outline_width_pixels)};
    }
    return {};
}

[[nodiscard]] inline RenderInstance make_render_instance(
    const core::LwcTransform& transform,
    const core::Vec3d& camera_origin,
    StyleMode style,
    MaterialStyleOverrides material = {}) noexcept {
    const auto relative_position = core::to_render_relative(transform.position, camera_origin);
    return {
        relative_position,
        {static_cast<float>(transform.rotation_deg.pitch),
         static_cast<float>(transform.rotation_deg.yaw),
         static_cast<float>(transform.rotation_deg.roll)},
        {static_cast<float>(transform.scale.x),
         static_cast<float>(transform.scale.y),
         static_cast<float>(transform.scale.z)},
        style,
        material
    };
}

}  // namespace aznora::render
