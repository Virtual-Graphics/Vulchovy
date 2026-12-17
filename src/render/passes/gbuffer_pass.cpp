#include "render/passes/gbuffer_pass.h"

#include "render/render_blackboard.h"
#include "render/resources/material.h"
#include "render/resources/mesh_gpu.h"
#include "render/shaders/embedded_shaders.h"

#include <array>

namespace vulchovy::render {
namespace {

struct alignas(16) CameraUBO {
    glm::mat4 view_proj;
    glm::mat4 unjittered_view_proj;
    glm::mat4 prev_view_proj;
    glm::vec4 position;
};

struct alignas(16) PerDrawUBO {
    glm::mat4 model;
    glm::mat4 prev_model;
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
            gbuffer.velocity = builder.create_image("GBufferVelocity", {
                .format = rhi::ImageFormat::RG16Float,
                .extent = extent,
            });

            builder.write_color(0, gbuffer.position, { .load = rhi::LoadOp::Clear, .clear = { 0.0f, 0.0f, 0.0f, 0.0f } });
            builder.write_color(1, gbuffer.normal,   { .load = rhi::LoadOp::Clear, .clear = { 0.0f, 0.0f, 0.0f, 0.0f } });
            builder.write_color(2, gbuffer.albedo,   { .load = rhi::LoadOp::Clear, .clear = { 0.0f, 0.0f, 0.0f, 1.0f } });
            builder.write_color(3, gbuffer.material, { .load = rhi::LoadOp::Clear, .clear = { 0.0f, 0.5f, 0.0f, 0.0f } });
            builder.write_color(4, gbuffer.emissive, { .load = rhi::LoadOp::Clear, .clear = { 0.0f, 0.0f, 0.0f, 0.0f } });
            builder.write_color(5, gbuffer.velocity, { .load = rhi::LoadOp::Clear, .clear = { 0.0f, 0.0f, 0.0f, 0.0f } });

            if (main.depth) {
                gbuffer.depth = main.depth;
                builder.write_depth(main.depth, { .load = rhi::LoadOp::Clear, .clear = 1.0f });
            }
        },
        [this, scene](const PassData&, const fg::Resources& res, RenderContext& ctx) {
            auto& cmd = ctx.commands();

            const auto& render_data = scene->data;
            ctx.push_uniform(kCameraBinding, CameraUBO{
                scene->jittered_view_proj,
                scene->unjittered_view_proj,
                scene->prev_view_proj,
                glm::vec4(render_data.camera_.position_, 1.0f),
            });

            const auto formats = res.attachment_formats();
            rhi::GraphicsPipeline* back_cull_pipeline = nullptr;
            rhi::GraphicsPipeline* no_cull_pipeline   = nullptr;
            rhi::GraphicsPipeline* bound_pipeline     = nullptr;
            const MeshGPU*         bound_mesh         = nullptr;
            std::array<const Texture*, 5> bound_textures{};

            auto bind_tex = [&](std::uint32_t slot, const Texture* tex) {
                if (bound_textures[slot] != tex) {
                    cmd.bind_sampled_image(slot, tex->view(), tex->sampler());
                    bound_textures[slot] = tex;
                }
            };

            for (const auto& m : scene->meshes) {
                if (m.material.alpha_mode_ == AlphaMode::Blend || m.index_count == 0) continue;
                if (!scene->camera_frustum.intersects(m.world_bounds)) {
                    if (scene->stats) ++scene->stats->gbuffer_culled;
                    continue;
                }
                if (scene->stats) ++scene->stats->gbuffer_draws;

                rhi::GraphicsPipeline*& target_pipeline = m.material.double_sided_ ? no_cull_pipeline : back_cull_pipeline;
                if (!target_pipeline) {
                    const auto cull = m.material.double_sided_ ? rhi::CullMode::None : rhi::CullMode::Back;
                    target_pipeline = &get_or_create_pipeline(ctx.device(), formats, cull);
                }
                if (bound_pipeline != target_pipeline) {
                    cmd.bind_pipeline(*target_pipeline);
                    bound_pipeline = target_pipeline;
                }

                bind_tex(kBaseColorSlot, m.material.base_color_texture_);
                bind_tex(kMetallicRoughnessSlot, m.material.metallic_roughness_texture_);
                bind_tex(kNormalSlot, m.material.normal_texture_);
                bind_tex(kOcclusionSlot, m.material.occlusion_texture_);
                bind_tex(kEmissiveSlot, m.material.emissive_texture_);

                ctx.push_uniform(kPerDrawBinding, PerDrawUBO{
                    .model             = m.world_transform,
                    .prev_model        = m.prev_world_transform,
                    .normal_matrix     = m.normal_matrix,
                    .base_color_factor = m.material.base_color_factor_,
                    .pbr_factors       = glm::vec4(m.material.metallic_factor_, m.material.roughness_factor_,
                                                   m.material.normal_scale_, m.material.occlusion_strength_),
                    .emissive_alpha    = glm::vec4(m.material.emissive_factor_, m.material.alpha_cutoff_),
                    .flags             = glm::vec4(m.material.alpha_mode_ == AlphaMode::Mask ? 1.0f : 0.0f,
                                                   m.material.double_sided_ ? 1.0f : 0.0f,
                                                   m.material.has_normal_map_ ? 1.0f : 0.0f,
                                                   0.0f),
                });

                if (bound_mesh != m.mesh) {
                    cmd.bind_vertex_buffer(0, m.mesh->vertices);
                    cmd.bind_index_buffer(m.mesh->indices, rhi::IndexType::Uint32);
                    bound_mesh = m.mesh;
                }
                cmd.draw_indexed(m.index_count, m.index_offset);
            }
        });

    blackboard.set<GBufferData>(gbuffer);
}

} // namespace vulchovy::render
