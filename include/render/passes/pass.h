#pragma once

#include "render/culling.h"
#include "render/frame_graph/frame_graph.h"
#include "render/render_data.h"
#include "render/resources/material.h"
#include "render/resources/texture.h"
#include "rhi/command_buffer.h"
#include "rhi/device.h"
#include "rhi/pipeline.h"

#include <cstdint>
#include <glm/glm.hpp>
#include <memory>
#include <utility>
#include <vector>

namespace vulchovy::render {

struct MeshGPU;

struct ResolvedMaterial {
    glm::vec4 base_color_factor_{ 0.9f, 0.9f, 0.9f, 1.0f };
    float     metallic_factor_    = 0.0f;
    float     roughness_factor_   = 0.5f;
    float     normal_scale_       = 1.0f;
    float     occlusion_strength_ = 1.0f;
    glm::vec3 emissive_factor_{ 0.0f };
    AlphaMode alpha_mode_         = AlphaMode::Opaque;
    float     alpha_cutoff_       = 0.5f;
    bool      double_sided_       = false;
    bool      has_normal_map_     = false;

    const Texture* base_color_texture_         = nullptr;
    const Texture* metallic_roughness_texture_ = nullptr;
    const Texture* normal_texture_             = nullptr;
    const Texture* occlusion_texture_          = nullptr;
    const Texture* emissive_texture_           = nullptr;
};

// Resolved mesh submesh draw: GPU resource pointers ready for recording.
struct MeshDraw {
    const MeshGPU*   mesh         = nullptr;
    std::uint32_t    index_offset = 0;
    std::uint32_t    index_count  = 0;
    ResolvedMaterial material;
    glm::mat4        world_transform{ 1.0f };
    glm::mat4        prev_world_transform{ 1.0f };
    glm::mat4        normal_matrix{ 1.0f };
    AABB             world_bounds{};
    std::uint32_t    entity_id    = 0;
};

// Resolved sprite draw: texture pointer (null = pass white fallback) + display params.
struct SpriteDraw {
    const Texture* texture; // null = use pass white fallback
    glm::vec4      color;
    glm::vec4      uv_rect;
    glm::vec2      pivot;
    glm::vec2      flip; // {flip_x ? 1 : 0, flip_y ? 1 : 0}
    std::int32_t   sorting_order;
    glm::mat4      world_transform;
    AABB           world_bounds{};
    std::uint32_t  entity_id = 0;
};

// Resolved screen-space UI quad draw.
struct UIQuadDraw {
    const Texture* texture = nullptr; // null = use pass white fallback
    glm::vec4      rect{ 0.0f };
    glm::vec4      uv_rect{ 0.0f, 0.0f, 1.0f, 1.0f };
    glm::vec4      color{ 1.0f };
    glm::vec4      clip_rect{ 0.0f, 0.0f, -1.0f, -1.0f };
    std::int32_t   sorting_order = 0;
    UIShaderMode   shader_mode   = UIShaderMode::Image;
    float          px_range      = 4.0f;
};

// Per-invocation resolved scene snapshot shared by all passes in one add_scene_passes() call.
struct ResolvedScene {
    RenderData                   data;
    Frustum                      camera_frustum;
    glm::mat4                    jittered_view_proj{ 1.0f };
    glm::mat4                    unjittered_view_proj{ 1.0f };
    glm::mat4                    prev_view_proj{ 1.0f };
    bool                         has_prev_view_proj = false;
    std::shared_ptr<RenderStats> stats;
    const Texture*               skybox = nullptr;
    std::vector<MeshDraw>        meshes;
    std::vector<SpriteDraw>      sprites;
    std::vector<UIQuadDraw>      ui_quads;
};

// Abstract base for Frame Graph feature passes.
// Holds persistent GPU state (shader desc + AttachmentFormats-keyed PSO cache) and registers into a FrameGraph.
class Pass {
public:
    virtual ~Pass() = default;
    Pass(const Pass&)            = delete;
    Pass& operator=(const Pass&) = delete;

    virtual const char* name() const = 0;
    virtual void add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                              const std::shared_ptr<const ResolvedScene>& scene) = 0;

protected:
    Pass() = default;

    void set_shaders(const char* vertex_source, const char* fragment_source);
    rhi::GraphicsPipeline& get_or_create_pipeline(rhi::Device& device, const rhi::AttachmentFormats& formats);
    rhi::GraphicsPipeline& get_or_create_pipeline(rhi::Device& device, const rhi::AttachmentFormats& formats,
                                                  rhi::CullMode cull_mode);
    static void draw_mesh(rhi::CommandBuffer& commands, const MeshGPU& mesh);
    static void draw_mesh(rhi::CommandBuffer& commands, const MeshGPU& mesh,
                          std::uint32_t index_offset, std::uint32_t index_count);

    rhi::GraphicsPipelineDesc pipeline_desc_;

private:
    struct PipelineKey {
        rhi::AttachmentFormats formats;
        rhi::CullMode          cull_mode;
        bool operator==(const PipelineKey&) const = default;
    };
    std::vector<std::pair<PipelineKey, std::shared_ptr<rhi::GraphicsPipeline>>> pipeline_cache_;
};

} // namespace vulchovy::render
