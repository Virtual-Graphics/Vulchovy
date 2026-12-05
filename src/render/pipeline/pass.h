#pragma once

#include "rhi/command_buffer.h"
#include "rhi/device.h"
#include "rhi/pipeline.h"
#include "render/render_data.h"
#include "render/resources/texture.h"

#include <cstdint>
#include <glm/glm.hpp>
#include <memory>
#include <optional>

namespace vulchovy::render {

struct MeshGPU;
struct Material;
struct RenderData;
struct RenderAttachments;

struct Sprite {
    const Texture* texture_ = nullptr;
    glm::vec4 color_{ 1.0f };
    glm::vec4 uv_rect_{ 0.0f, 0.0f, 1.0f, 1.0f };
    glm::vec2 pivot_{ 0.5f, 0.5f };
    bool flip_x_                = false;
    bool flip_y_                = false;
    std::int32_t sorting_order_ = 0;
};

// One drawable after the renderer has resolved its resource handles.
struct DrawItem {
    RenderItemKind kind_ = RenderItemKind::Mesh;
    glm::mat4 world_transform_{ 1.0f };

    const MeshGPU* mesh_      = nullptr;
    const Material* material_ = nullptr;

    Sprite sprite_;
};

// Shared state threaded through every pass of a frame. Passes may write to it
// so that later passes can consume their results (e.g. shadow map).
struct PassContext {
    const RenderData& data_;
    rhi::CommandBuffer& commands_;           // public RHI only; no GL types
    const RenderAttachments* attachments_ = nullptr;
    std::uint32_t output_width_  = 0;
    std::uint32_t output_height_ = 0;
    std::optional<Texture> shadow_map_;
    glm::mat4 light_view_proj_{ 1.0f };
};

class Pass {
public:
    virtual ~Pass() = default;

    Pass(const Pass&) = delete;
    Pass& operator=(const Pass&) = delete;

    virtual const char* name() const = 0;
    virtual bool enabled(const RenderData& data) const { return true; }

    virtual void prepare(PassContext& ctx) = 0;
    virtual void draw(PassContext& ctx, const DrawItem& item) = 0;
    void finish(PassContext& ctx) { ctx.commands_.end_rendering(); }

protected:
    Pass() = default;

    // Compile shaders and create the pipeline. Call after filling pipeline_desc_.
    void load_shaders(rhi::Device& device, const char* vertex_source, const char* fragment_source);

    // Open a rendering scope targeting either the offscreen attachments or the
    // window framebuffer depending on ctx.attachments_.
    void begin_output(PassContext& ctx, rhi::ColorAttachmentOps color, rhi::DepthAttachmentOps depth);

    void bind_pipeline(PassContext& ctx);

    // Records vertex + index buffer binds and a draw_indexed call for mesh.
    static void draw_mesh(rhi::CommandBuffer& commands, const MeshGPU& mesh);

    rhi::GraphicsPipelineDesc pipeline_desc_;
    std::shared_ptr<rhi::GraphicsPipeline> pipeline_;
};

} // namespace vulchovy::render
