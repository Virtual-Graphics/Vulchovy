#pragma once

#include "render/resources/resources_handle.h"

#include <cstdint>
#include <glm/glm.hpp>

namespace vulchovy::render {

enum class AlphaMode : std::uint8_t {
    Opaque = 0,
    Mask   = 1,
    Blend  = 2,
};

struct Material {
    glm::vec4 base_color_factor_{ 0.9f, 0.9f, 0.9f, 1.0f }; // linear RGBA
    float     metallic_factor_    = 0.0f;
    float     roughness_factor_   = 0.5f;
    float     normal_scale_       = 1.0f;
    float     occlusion_strength_ = 1.0f;
    glm::vec3 emissive_factor_{ 0.0f };                     // linear HDR RGB

    TextureHandle base_color_texture_{};
    TextureHandle metallic_roughness_texture_{};
    TextureHandle normal_texture_{};
    TextureHandle occlusion_texture_{};
    TextureHandle emissive_texture_{};

    AlphaMode alpha_mode_   = AlphaMode::Opaque;
    float     alpha_cutoff_ = 0.5f;
    bool      double_sided_ = false;
};

} // namespace vulchovy::render
