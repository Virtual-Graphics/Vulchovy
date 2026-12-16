#include "render/passes/gbuffer_pass.h"

#include "render/render_blackboard.h"
#include "render/resources/material.h"
#include "render/resources/mesh_gpu.h"
#include "render/shaders/embedded_shaders.h"

#include <glm/gtc/matrix_inverse.hpp>

namespace vulchovy::render {
namespace {

struct alignas(16) CameraUBO {
    glm::mat4 view_proj;
    glm::vec4 position;
};

struct alignas(16) PerDrawUBO {
    glm::mat4 model;
    glm::mat4 normal_matrix;
    glm::vec4 base_color_factor;
    glm::vec4 pbr_factors;
    glm::vec4 emissive_alpha;
    glm::vec4 flags;
};

constexpr std::uint32_t kCameraBinding         = 0;
constexpr std::uint32_t kPerDrawBinding        = 1;
constexpr std::uint32_t kBaseColorSlot         = 0;
constexpr std::uint32_t kMetallicRoughnessSlot = 1;
constexpr std::uint32_t kNormalSlot            = 2;
constexpr std::uint32_t kOcclusionSlot         = 3;
constexpr std::uint32_t kEmissiveSlot          = 4;

} // namespace

GBufferPass::GBufferPass(rhi::Device&) {
    pipeline_desc_.vertex_layout = mesh_vertex_layout();
    pipeline_desc_.cull_mode     = rhi::CullMode::Back;
    pipeline_desc_.depth         = { .test = true, .write = true };
    set_shaders(shaders::gbuffer_vert, shaders::gbuffer_frag);
}

void GBufferPass::add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                               const std::shared_ptr<const ResolvedScene>& scene) {
    struct PassData {};

    GBufferData gbuffer{};

    graph.add_graphics_pass<PassData>(name(),
        [&](fg::GraphicsBuilder& builder, PassData&) {
            const auto& main = blackboard.get<MainTargetData>();
            const rhi::Extent3D extent{ main.width, main.height, 1 };

            gbuffer.position = builder.create_image("GBufferPosition", {
                .format = rhi::ImageFormat::RGBA32Float,
                .extent = extent,
            });
            gbuffer.normal = builder.create_image("GBufferNormal", {
                .format = rhi::ImageFormat::RGBA16Float,
                .extent = extent,
            });
            gbuffer.albedo = builder.create_image("GBufferAlbedo", {
                .format = rhi::ImageFormat::RGBA16Float,
                .extent = extent,
            });
            gbuffer.material = builder.create_image("GBufferMaterial", {
                .format = rhi::ImageFormat::RGBA8UNorm,
                .extent = extent,
            });
            gbuffer.emissive = builder.create_image("GBufferEmissive", {
                .format = rhi::ImageFormat::RGBA16Float,
                .extent = extent,
            });

            builder.write_color(0, gbuffer.position, { .load = rhi::LoadOp::Clear, .clear = { 0.0f, 0.0f, 0.0f, 0.0f } });
            builder.write_color(1, gbuffer.normal,   { .load = rhi::LoadOp::Clear, .clear = { 0.0f, 0.0f, 0.0f, 0.0f } });
            builder.write_color(2, gbuffer.albedo,   { .load = rhi::LoadOp::Clear, .clear = { 0.0f, 0.0f, 0.0f, 1.0f } });
            builder.write_color(3, gbuffer.material, { .load = rhi::LoadOp::Clear, .clear = { 0.0f, 0.5f, 0.0f, 0.0f } });
            builder.write_color(4, gbuffer.emissive, { .load = rhi::LoadOp::Clear, .clear = { 0.0f, 0.0f, 0.0f, 0.0f } });

            if (main.depth) {
                gbuffer.depth = main.depth;
                builder.write_depth(main.depth, { .load = rhi::LoadOp::Clear, .clear = 1.0f });
            }
        },
        [this, scene](const PassData&, const fg::Resources& res, RenderContext& ctx) {
            auto& cmd = ctx.commands();

            const auto& render_data = scene->data;
            ctx.push_uniform(kCameraBinding, CameraUBO{
                render_data.camera_.projection_ * render_data.camera_.view_,
                glm::vec4(render_data.camera_.position_, 1.0f),
            });

            const auto formats = res.attachment_formats();
            for (const auto& m : scene->meshes) {
                if (m.material.alpha_mode_ == AlphaMode::Blend) continue;
                if (!scene->camera_frustum.intersects(m.world_bounds)) {
                    if (scene->stats) ++scene->stats->gbuffer_culled;
                    continue;
                }
                if (scene->stats) ++scene->stats->gbuffer_draws;

                const auto cull = m.material.double_sided_ ? rhi::CullMode::None : rhi::CullMode::Back;
                cmd.bind_pipeline(get_or_create_pipeline(ctx.device(), formats, cull));

                cmd.bind_sampled_image(kBaseColorSlot, m.material.base_color_texture_->view(),
                                       m.material.base_color_texture_->sampler());
                cmd.bind_sampled_image(kMetallicRoughnessSlot, m.material.metallic_roughness_texture_->view(),
                                       m.material.metallic_roughness_texture_->sampler());
                cmd.bind_sampled_image(kNormalSlot, m.material.normal_texture_->view(),
                                       m.material.normal_texture_->sampler());
                cmd.bind_sampled_image(kOcclusionSlot, m.material.occlusion_texture_->view(),
                                       m.material.occlusion_texture_->sampler());
                cmd.bind_sampled_image(kEmissiveSlot, m.material.emissive_texture_->view(),
                                       m.material.emissive_texture_->sampler());

                ctx.push_uniform(kPerDrawBinding, PerDrawUBO{
                    .model             = m.world_transform,
                    .normal_matrix     = glm::mat4(glm::transpose(glm::inverse(glm::mat3(m.world_transform)))),
                    .base_color_factor = m.material.base_color_factor_,
                    .pbr_factors       = glm::vec4(m.material.metallic_factor_, m.material.roughness_factor_,
                                                   m.material.normal_scale_, m.material.occlusion_strength_),
                    .emissive_alpha    = glm::vec4(m.material.emissive_factor_, m.material.alpha_cutoff_),
                    .flags             = glm::vec4(m.material.alpha_mode_ == AlphaMode::Mask ? 1.0f : 0.0f,
                                                   m.material.double_sided_ ? 1.0f : 0.0f,
                                                   m.material.has_normal_map_ ? 1.0f : 0.0f,
                                                   0.0f),
                });
                draw_mesh(cmd, *m.mesh, m.index_offset, m.index_count);
            }
        });

    blackboard.set<GBufferData>(gbuffer);
}

} // namespace vulchovy::render
