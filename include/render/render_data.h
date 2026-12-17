#pragma once

#include "render/camera.h"
#include "render/resources/resources_handle.h"

#include <cstdint>
#include <glm/glm.hpp>
#include <optional>
#include <vector>

namespace vulchovy::render {

inline constexpr std::uint32_t kShadowCascadeCount = 4;

struct DirectionalLightShadow {
    bool          enabled_          = true;
    std::uint32_t map_size_         = 2048;
    float         max_distance_     = 60.0f;
    float         cascade_lambda_   = 0.65f;
    float         caster_extrusion_ = 25.0f;
    float         depth_bias_       = 0.001f;
    float         normal_bias_      = 1.5f; // normal offset in shadow-map texels
};

struct DirectionalLight {
    glm::vec3            direction_{ 0.0f, -1.0f, 0.0f };
    glm::vec3            color_{ 1.0f };
    float                intensity_ = 1.0f;
    DirectionalLightShadow shadow_;
};

struct PointLight {
    glm::vec3 position_{ 0.0f };
    glm::vec3 color_{ 1.0f };
    float     intensity_ = 1.0f;
    float     range_     = 10.0f;
};

enum class AntiAliasingMode : std::uint8_t {
    None = 0,
    FXAA = 1,
    TAA  = 2,
};

struct Environment {
    glm::vec3          ambient_color_{ 0.1f };
    glm::vec4          clear_color_{ 0.1f, 0.1f, 0.1f, 1.0f };
    TextureHandle      skybox_;
    bool               skybox_enabled_  = false;
    bool               hdr_enabled_     = false;
    bool               bloom_enabled_   = false;
    float              bloom_threshold_ = 1.0f;
    float              bloom_intensity_ = 0.35f;
    float              exposure_        = 1.0f;
    float              ibl_intensity_   = 1.0f;
    AntiAliasingMode   anti_aliasing_   = AntiAliasingMode::FXAA;
    bool               ao_enabled_      = true;
    float              ao_radius_       = 0.5f;
    float              ao_intensity_    = 1.0f;
    bool               cas_enabled_     = false;
    float              cas_sharpness_   = 0.5f;
};

// A single mesh draw: transform + GPU resource handles.
// materials_ maps SubMesh::material_slot_ -> MaterialHandle (falls back to materials_[0] if slot is out of range).
struct MeshItem {
    MeshHandle                  mesh_;
    std::vector<MaterialHandle> materials_;
    glm::mat4                   world_transform_{ 1.0f };
    std::uint32_t               entity_id_ = 0;
};

// A single sprite draw: texture + display parameters + sort order.
struct SpriteItem {
    TextureHandle  texture_;
    glm::vec4      color_{ 1.0f };
    glm::vec4      uv_rect_{ 0.0f, 0.0f, 1.0f, 1.0f };
    glm::vec2      pivot_{ 0.5f, 0.5f };
    bool           flip_x_         = false;
    bool           flip_y_         = false;
    std::int32_t   sorting_order_  = 0;
    glm::mat4      world_transform_{ 1.0f };
    std::uint32_t  entity_id_      = 0;
};

enum class UIShaderMode : std::uint8_t {
    Image = 0, // Solid color, RGBA image, or RGBA bitmap font atlas
    MSDF  = 1, // Reserved for MSDF font atlases
};

// A single screen-space UI quad (top-left origin, pixel coordinates), drawn after post-processing.
struct UIQuadItem {
    TextureHandle texture_;
    glm::vec4     rect_{ 0.0f };                         // x, y, width, height in pixels
    glm::vec4     uv_rect_{ 0.0f, 0.0f, 1.0f, 1.0f };    // u0, v0, u1, v1
    glm::vec4     color_{ 1.0f };                        // display-space RGBA color
    glm::vec4     clip_rect_{ 0.0f, 0.0f, -1.0f, -1.0f };// reserved scissor rect (w/h < 0 = disabled)
    std::int32_t  sorting_order_ = 0;
    UIShaderMode  shader_mode_   = UIShaderMode::Image;
    float         px_range_      = 4.0f;                 // reserved for MSDF
};

// All inputs for rendering one frame.
struct RenderData {
    CameraData   camera_;
    Environment  environment_;
    std::optional<DirectionalLight> directional_light_;
    std::vector<PointLight> point_lights_;
    std::vector<MeshItem>   meshes_;
    std::vector<SpriteItem> sprites_;
    std::vector<UIQuadItem> ui_quads_;
};

struct DebugLine {
    glm::vec3 start{ 0.0f };
    glm::vec3 end{ 0.0f };
    glm::vec4 color{ 1.0f };
    bool      depth_tested = true;
};

struct DebugDrawData {
    std::vector<DebugLine> lines;
};

struct RenderStats {
    std::uint32_t meshes_submitted   = 0;
    std::uint32_t gbuffer_draws      = 0;
    std::uint32_t gbuffer_culled     = 0;
    std::uint32_t transparent_draws  = 0;
    std::uint32_t transparent_culled = 0;
    std::uint32_t shadow_draws       = 0;
    std::uint32_t shadow_culled      = 0;
    std::uint32_t sprites_submitted  = 0;
    std::uint32_t sprites_drawn      = 0;
    std::uint32_t sprites_culled     = 0;
    std::uint32_t ui_quads_submitted = 0;
    std::uint32_t ui_quads_drawn     = 0;
};

} // namespace vulchovy::render
