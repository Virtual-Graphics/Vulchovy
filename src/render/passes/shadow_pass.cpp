#include "render/passes/shadow_pass.h"

#include "render/render_blackboard.h"
#include "render/resources/mesh_gpu.h"
#include "render/shaders/embedded_shaders.h"

#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace vulchovy::render {
namespace {

glm::mat4 light_view_projection(const DirectionalLight& light) {
    const float distance      = light.shadow_.far_ * 0.5f;
    const glm::vec3 direction = glm::normalize(light.direction_);
    const glm::vec3 center    = light.shadow_.center_;
    const glm::vec3 eye       = center - direction * distance;

    const glm::vec3 up = std::abs(glm::dot(direction, glm::vec3{ 0.0f, 1.0f, 0.0f })) > 0.99f
                             ? glm::vec3{ 0.0f, 0.0f, 1.0f }
                             : glm::vec3{ 0.0f, 1.0f, 0.0f };

    const glm::mat4 view       = glm::lookAt(eye, center, up);
    const float extent         = light.shadow_.extent_;
    const glm::mat4 projection = glm::ortho(-extent, extent, -extent, extent,
                                            light.shadow_.near_, light.shadow_.far_);
    return projection * view;
}

struct alignas(16) ShadowSceneUBO {
    glm::mat4 light_view_proj;
};
struct alignas(16) ShadowPerDrawUBO {
    glm::mat4 model;
    glm::vec4 alpha_params; // x = is_mask, y = alpha_cutoff, z = base_color_alpha
};

constexpr std::uint32_t kSceneBinding   = 0;
constexpr std::uint32_t kPerDrawBinding = 1;
constexpr std::uint32_t kBaseColorSlot  = 0;

} // namespace

ShadowPass::ShadowPass(rhi::Device& /*device*/) {
    pipeline_desc_.vertex_layout  = mesh_vertex_layout();
    pipeline_desc_.cull_mode      = rhi::CullMode::Back;
    pipeline_desc_.depth          = { .test = true, .write = true };
    pipeline_desc_.polygon_offset = { .enabled = true, .factor = 2.0f, .units = 4.0f };
    set_shaders(shaders::shadow_vert, shaders::shadow_frag);
}

void ShadowPass::add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                              const std::shared_ptr<const ResolvedScene>& scene) {
    if (!scene->data.directional_light_ || !scene->data.directional_light_->shadow_.enabled_ ||
        scene->meshes.empty()) {
        return;
    }

    const auto& light    = *scene->data.directional_light_;
    const auto  map_size = light.shadow_.map_size_;
    const glm::mat4 lvp  = light_view_projection(light);

    struct PassData {
        glm::mat4 light_view_proj;
    };

    graph.add_graphics_pass<PassData>(name(),
        [&](fg::GraphicsBuilder& builder, PassData& data) {
            data.light_view_proj = lvp;

            const fg::ImageHandle shadow_map = builder.create_image("ShadowMap", {
                .dimension = rhi::ImageDimension::D2,
                .format    = rhi::ImageFormat::D32Float,
                .extent    = { map_size, map_size, 1 },
            });

            builder.write_depth(shadow_map, { .load = rhi::LoadOp::Clear, .clear = 1.0f });
            blackboard.set<ShadowData>(ShadowData{
                .shadow_map      = shadow_map,
                .light_view_proj = lvp,
            });
        },
        [this, scene](const PassData& data, const fg::Resources& res, RenderContext& ctx) {
            auto& cmd = ctx.commands();
            const auto formats       = res.attachment_formats();
            const auto light_frustum = Frustum::from_view_projection(data.light_view_proj);
            ctx.push_uniform(kSceneBinding, ShadowSceneUBO{ data.light_view_proj });

            for (const auto& m : scene->meshes) {
                if (m.material.alpha_mode_ == AlphaMode::Blend) continue;
                if (!light_frustum.intersects(m.world_bounds)) {
                    if (scene->stats) ++scene->stats->shadow_culled;
                    continue;
                }
                if (scene->stats) ++scene->stats->shadow_draws;

                const auto cull = m.material.double_sided_ ? rhi::CullMode::None : rhi::CullMode::Back;
                cmd.bind_pipeline(get_or_create_pipeline(ctx.device(), formats, cull));
                cmd.bind_sampled_image(kBaseColorSlot, m.material.base_color_texture_->view(),
                                       m.material.base_color_texture_->sampler());
                ctx.push_uniform(kPerDrawBinding, ShadowPerDrawUBO{
                    m.world_transform,
                    glm::vec4(m.material.alpha_mode_ == AlphaMode::Mask ? 1.0f : 0.0f,
                              m.material.alpha_cutoff_,
                              m.material.base_color_factor_.a,
                              0.0f),
                });
                draw_mesh(cmd, *m.mesh, m.index_offset, m.index_count);
            }
        });
}

} // namespace vulchovy::render
