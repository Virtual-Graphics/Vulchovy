#include "render/passes/skybox_pass.h"

#include "render/render_blackboard.h"
#include "render/shaders/embedded_shaders.h"

#include <glm/gtc/matrix_inverse.hpp>

namespace vulchovy::render {
namespace {

struct alignas(16) SkyboxUBO {
    glm::mat4 inv_view_proj;
    glm::vec4 camera_pos;
    glm::vec4 sun_direction;
    glm::vec4 sun_color;
    glm::vec4 ambient_color;
};

constexpr std::uint32_t kSkyboxUboBinding = 0;
constexpr std::uint32_t kSkyboxMapSlot    = 0;

} // namespace

SkyboxPass::SkyboxPass(rhi::Device& device) {
    pipeline_desc_.topology = rhi::PrimitiveTopology::Triangles;
    pipeline_desc_.depth    = { .test = true, .write = false, .func = rhi::CompareOp::LessEqual };
    pipeline_desc_.blend    = { .enabled = false };
    set_shaders(shaders::skybox_vert, shaders::skybox_frag);

    equirect_sampler_ = device.create_sampler({
        .address_u = rhi::AddressMode::Repeat,
        .address_v = rhi::AddressMode::ClampToEdge,
        .address_w = rhi::AddressMode::ClampToEdge,
    });
}

void SkyboxPass::add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                              const std::shared_ptr<const ResolvedScene>& scene) {
    if (!scene->data.environment_.skybox_enabled_ && scene->skybox == nullptr) return;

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
        [this, scene](const PassData&, const fg::Resources& res, RenderContext& ctx) {
            auto& cmd = ctx.commands();
            cmd.bind_pipeline(get_or_create_pipeline(ctx.device(), res.attachment_formats()));

            const auto& render_data = scene->data;
            const glm::mat4 view_proj = render_data.camera_.projection_ * render_data.camera_.view_;

            glm::vec4 sun_dir{ 0.0f };
            glm::vec4 sun_col{ 0.0f };
            if (render_data.directional_light_) {
                const auto& light = *render_data.directional_light_;
                sun_dir = glm::vec4(-glm::normalize(light.direction_), 1.0f);
                sun_col = glm::vec4(light.color_ * light.intensity_, 0.0f);
            }
            if (scene->skybox != nullptr) {
                sun_col.w = 1.0f;
                cmd.bind_sampled_image(kSkyboxMapSlot, scene->skybox->view(), *equirect_sampler_);
            }

            ctx.push_uniform(kSkyboxUboBinding, SkyboxUBO{
                glm::inverse(view_proj),
                glm::vec4(render_data.camera_.position_, 1.0f),
                sun_dir,
                sun_col,
                glm::vec4(render_data.environment_.ambient_color_, 0.0f),
            });
            cmd.draw(3);
        });
}

} // namespace vulchovy::render
