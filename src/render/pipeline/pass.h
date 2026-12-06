#pragma once

#include "rhi/command_buffer.h"
#include "rhi/device.h"
#include "rhi/pipeline.h"
#include "render/render_context.h"
#include "render/render_data.h"
#include "render/resources/texture.h"

#include <cstdint>
#include <glm/glm.hpp>
#include <memory>
#include <optional>
#include <span>

namespace vulchovy::render {

struct MeshGPU;
struct Material;
struct RenderData;
struct RenderAttachments;

// Resolved mesh draw: GPU resource pointers ready for recording.
struct MeshDraw {
    const MeshGPU*  mesh;
    const Material* material;
    glm::mat4       world_transform;
};

// Resolved sprite draw: texture pointer (null = pass white fallback) + display params.
struct SpriteDraw {
    const Texture* texture;      // null = use pass white fallback
    glm::vec4      color;
    glm::vec4      uv_rect;
    glm::vec2      pivot;
    glm::vec2      flip;         // {flip_x ? 1 : 0, flip_y ? 1 : 0}
    std::int32_t   sorting_order;
    glm::mat4      world_transform;
};

// Shared state threaded through every pass of a frame.
// Pipeline fills meshes/sprites before calling execute(); passes read them.
struct PassContext {
    const RenderData&         data_;
    RenderContext&            render_;
    rhi::CommandBuffer&       commands_;  // 当前录制帧的 render_.commands()
    const RenderAttachments*  attachments_ = nullptr;
    std::uint32_t             output_width_  = 0;
    std::uint32_t             output_height_ = 0;

    // Resolved draws. Set by Pipeline before each pass executes.
    std::span<const MeshDraw>   meshes;
    std::span<const SpriteDraw> sprites;

    // Inter-pass outputs written by ShadowPass, consumed by ForwardPass.
    std::optional<Texture>  shadow_map_;
    glm::mat4               light_view_proj_{ 1.0f };
};

// ---------------------------------------------------------------------------
// Abstract base — all shared helpers live here.
// ---------------------------------------------------------------------------
class Pass {
public:
    virtual ~Pass() = default;
    Pass(const Pass&)            = delete;
    Pass& operator=(const Pass&) = delete;

    virtual const char* name() const = 0;
    virtual bool enabled(const RenderData& data) const = 0;

    // Pipeline calls this once per active pass. Runs prepare → typed draw loop → finish.
    virtual void execute(PassContext& ctx) = 0;

protected:
    Pass() = default;

    void load_shaders(rhi::Device& device, const char* vertex_source,
                      const char* fragment_source);
    void begin_output(PassContext& ctx, rhi::ColorAttachmentOps color,
                      rhi::DepthAttachmentOps depth);
    void bind_pipeline(PassContext& ctx);
    void finish(PassContext& ctx) { ctx.commands_.end_rendering(); }

    static void draw_mesh(rhi::CommandBuffer& commands, const MeshGPU& mesh);

    rhi::GraphicsPipelineDesc              pipeline_desc_;
    std::shared_ptr<rhi::GraphicsPipeline> pipeline_;
};

// ---------------------------------------------------------------------------
// Base for passes that consume mesh draws (ShadowPass, ForwardPass).
// execute() = prepare → for each MeshDraw → draw → finish.
// ---------------------------------------------------------------------------
class MeshPass : public Pass {
public:
    void execute(PassContext& ctx) override final {
        prepare(ctx);
        for (const auto& m : ctx.meshes) draw(ctx, m);
        finish(ctx);
    }

protected:
    virtual void prepare(PassContext& ctx) = 0;
    virtual void draw(PassContext& ctx, const MeshDraw& mesh) = 0;
};

// ---------------------------------------------------------------------------
// Base for passes that consume sprite draws (SpritePass).
// execute() = prepare → for each SpriteDraw → draw → finish.
// ---------------------------------------------------------------------------
class SpritePassBase : public Pass {
public:
    void execute(PassContext& ctx) override final {
        prepare(ctx);
        for (const auto& s : ctx.sprites) draw(ctx, s);
        finish(ctx);
    }

protected:
    virtual void prepare(PassContext& ctx) = 0;
    virtual void draw(PassContext& ctx, const SpriteDraw& sprite) = 0;
};

} // namespace vulchovy::render
