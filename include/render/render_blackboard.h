#pragma once

#include "render/frame_graph/frame_graph.h"
#include "render/render_data.h"
#include "render/render_target.h"

#include <array>
#include <cstdint>
#include <glm/mat4x4.hpp>
#include <glm/vec4.hpp>
#include <string>
#include <string_view>

namespace vulchovy::render {

// Shared blackboard contracts for built-in scene passes and external extensions (e.g. Editor).
struct MainTargetData {
    fg::ImageHandle color;
    fg::ImageHandle depth;
    std::uint32_t   width            = 0;
    std::uint32_t   height           = 0;
    bool            is_backbuffer    = false;
    bool            depth_sampleable = true;
};

struct ShadowData {
    fg::ImageHandle                            shadow_map;
    std::array<glm::mat4, kShadowCascadeCount> cascade_view_proj{};
    glm::vec4                                  cascade_splits{ 0.0f };
    glm::vec4                                  cascade_texel_sizes{ 0.0f };
};

struct GBufferData {
    fg::ImageHandle position; // RGBA32Float: xyz = world pos, w = 1.0 geometry mask
    fg::ImageHandle normal;   // RGBA16Float: xyz = world normal
    fg::ImageHandle albedo;   // RGBA8UNorm:  rgb = sRGB albedo, a = ao
    fg::ImageHandle material; // RGBA8UNorm:  r = metallic, g = roughness
    fg::ImageHandle emissive; // RGBA16Float: rgb = linear HDR emissive
    fg::ImageHandle velocity; // RG16Float:   xy = UV-space motion vector (curr - prev)
    fg::ImageHandle depth;    // Scene depth buffer
};

struct IBLData {
    const rhi::ImageView* irradiance_view   = nullptr;
    const rhi::ImageView* prefilter_view    = nullptr;
    const rhi::ImageView* brdf_lut_view     = nullptr;
    float                 max_prefilter_lod = 0.0f;
};

struct AOData {
    fg::ImageHandle ao_map; // R8UNorm: screen-space visibility in [0, 1]
};

// Convenience helpers to import render targets into a FrameGraph as MainTargetData.
inline MainTargetData import_render_attachments(
    fg::FrameGraph& graph, std::string_view name, const RenderAttachments& attachments,
    rhi::ResourceUsage color_final = rhi::ResourceUsage::FragmentShaderRead,
    rhi::ResourceUsage depth_final = rhi::ResourceUsage::Undefined) {
    MainTargetData out{ .width = attachments.width, .height = attachments.height };
    if (attachments.color) {
        out.color = graph.import_image(std::string(name) + ".color", attachments.color->image_ptr(),
                                       rhi::ResourceUsage::Undefined, color_final);
    }
    if (attachments.depth) {
        out.depth = graph.import_image(std::string(name) + ".depth", attachments.depth->image_ptr(),
                                       rhi::ResourceUsage::Undefined, depth_final);
        out.depth_sampleable = rhi::has_usage(attachments.depth->image().desc().usage, rhi::ImageUsage::Sampled);
    }
    return out;
}

inline MainTargetData import_backbuffer_target(fg::FrameGraph& graph, std::string_view name,
                                               std::uint32_t width, std::uint32_t height) {
    const auto bb = graph.import_backbuffer(name, width, height);
    return MainTargetData{ .color = bb.color, .depth = bb.depth, .width = width, .height = height, .is_backbuffer = true };
}

} // namespace vulchovy::render
