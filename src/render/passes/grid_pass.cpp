#include "render/passes/grid_pass.h"

#include "render/render_blackboard.h"
#include "render/shaders/embedded_shaders.h"

namespace vulchovy::render {
namespace {

struct alignas(16) GridUBO {
    glm::mat4 view_proj;
    glm::vec4 view_pos;
    glm::vec4 params; // x = minor_step, y = major_step, z = grid_radius, w = fade_start
};

constexpr std::uint32_t kGridUboBinding = 0;

} // namespace

GridPass::GridPass(rhi::Device& device) {
    (void)device;
    pipeline_desc_.topology = rhi::PrimitiveTopology::Triangles;
    pipeline_desc_.depth    = { .test = true, .write = false, .func = rhi::CompareOp::LessEqual };
    pipeline_desc_.blend    = {
        .enabled   = true,
        .src_color = rhi::BlendFactor::SrcAlpha,
        .dst_color = rhi::BlendFactor::OneMinusSrcAlpha,
        .src_alpha = rhi::BlendFactor::One,
        .dst_alpha = rhi::BlendFactor::OneMinusSrcAlpha,
    };
    set_shaders(shaders::editor_grid_vert, shaders::editor_grid_frag);
}

void GridPass::add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                            const CameraData& camera, const EditorGridSettings& settings) {
    struct PassData {};

    graph.add_graphics_pass<PassData>(name(),
        [&](fg::GraphicsBuilder& builder, PassData&) {
            const auto& main = blackboard.get<MainTargetData>();
            if (main.color) {
                builder.write_color(0, main.color, { .load = rhi::LoadOp::Load });
            }
            if (main.depth) {
                builder.read_depth(main.depth);
            }
        },
        [this, camera, settings](const PassData&, const fg::Resources& res, RenderContext& ctx) {
            auto& cmd = ctx.commands();
            cmd.bind_pipeline(get_or_create_pipeline(ctx.device(), res.attachment_formats()));

            const GridUBO ubo{
                .view_proj = camera.projection_ * camera.view_,
                .view_pos  = glm::vec4(camera.position_, 1.0f),
                .params    = { settings.minor_step, settings.major_step, settings.grid_radius, settings.fade_start },
            };
            ctx.push_uniform(kGridUboBinding, ubo);
            cmd.draw(6);
        });
}

} // namespace vulchovy::render
