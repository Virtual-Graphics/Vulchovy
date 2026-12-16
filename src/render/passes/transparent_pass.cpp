#include "render/passes/transparent_pass.h"

#include "render/render_blackboard.h"
#include "render/resources/mesh_gpu.h"
#include "render/shaders/embedded_shaders.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace vulchovy::render {
namespace {

constexpr std::uint32_t kMaxPointLights = 64;

struct alignas(16) PointLightGPU {
    glm::vec4 position_range;
    glm::vec4 color_intensity;
};

struct alignas(16) ForwardSceneUBO {
    glm::mat4                                  view_proj;
    glm::vec4                                  view_pos;
    glm::vec4                                  view_row2;
    glm::vec4                                  ambient_color;
    glm::vec4                                  dir_light_dir;
    glm::vec4                                  dir_light_color;
    std::array<glm::mat4, kShadowCascadeCount> cascade_view_proj;
    glm::vec4                                  cascade_splits;
    glm::vec4                                  cascade_texel_sizes;
    glm::vec4                                  shadow_params;
    glm::vec4                                  ibl_params;
    std::array<PointLightGPU, kMaxPointLights> point_lights;
};

struct alignas(16) PerDrawUBO {
    glm::mat4 model;
    glm::mat4 normal_matrix;
    glm::vec4 base_color_factor;
    glm::vec4 pbr_factors;
    glm::vec4 emissive_alpha;
    glm::vec4 flags;
};

constexpr std::uint32_t kSceneUboBinding       = 0;
constexpr std::uint32_t kPerDrawBinding        = 1;
constexpr std::uint32_t kBaseColorSlot         = 0;
constexpr std::uint32_t kMetallicRoughnessSlot = 1;
constexpr std::uint32_t kNormalSlot            = 2;
constexpr std::uint32_t kOcclusionSlot         = 3;
constexpr std::uint32_t kEmissiveSlot          = 4;
constexpr std::uint32_t kShadowMapSlot         = 5;
constexpr std::uint32_t kIrradianceSlot        = 6;
constexpr std::uint32_t kPrefilterSlot         = 7;
constexpr std::uint32_t kBrdfLutSlot           = 8;

glm::vec3 srgb_to_linear(const glm::vec3& c) {
    return glm::pow(glm::max(c, glm::vec3(0.0f)), glm::vec3(2.2f));
}

} // namespace

TransparentPass::TransparentPass(rhi::Device& device) {
    pipeline_desc_.vertex_layout = mesh_vertex_layout();
    pipeline_desc_.cull_mode     = rhi::CullMode::Back;
    pipeline_desc_.depth         = { .test = true, .write = false, .func = rhi::CompareOp::LessEqual };
    pipeline_desc_.blend         = {
        .enabled   = true,
        .src_color = rhi::BlendFactor::SrcAlpha,
        .dst_color = rhi::BlendFactor::OneMinusSrcAlpha,
        .src_alpha = rhi::BlendFactor::One,
        .dst_alpha = rhi::BlendFactor::OneMinusSrcAlpha,
        .eq_color  = rhi::BlendEquation::Add,
        .eq_alpha  = rhi::BlendEquation::Add,
    };
    set_shaders(shaders::transparent_vert, shaders::transparent_frag);

    shadow_sampler_ = device.create_sampler({
        .address_u = rhi::AddressMode::ClampToEdge,
        .address_v = rhi::AddressMode::ClampToEdge,
        .address_w = rhi::AddressMode::ClampToEdge,
        .compare   = rhi::CompareOp::LessEqual,
    });

    ibl_cube_sampler_ = device.create_sampler({
        .min_filter = rhi::Filter::Linear,
        .mag_filter = rhi::Filter::Linear,
        .mip_filter = rhi::MipmapFilter::Linear,
        .address_u  = rhi::AddressMode::ClampToEdge,
        .address_v  = rhi::AddressMode::ClampToEdge,
        .address_w  = rhi::AddressMode::ClampToEdge,
    });

    brdf_lut_sampler_ = device.create_sampler({
        .min_filter = rhi::Filter::Linear,
        .mag_filter = rhi::Filter::Linear,
        .address_u  = rhi::AddressMode::ClampToEdge,
        .address_v  = rhi::AddressMode::ClampToEdge,
        .address_w  = rhi::AddressMode::ClampToEdge,
    });
}

void TransparentPass::add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                                   const std::shared_ptr<const ResolvedScene>& scene) {
    std::uint32_t visible_transparent = 0;
    std::uint32_t culled_transparent  = 0;
    for (const auto& m : scene->meshes) {
        if (m.material.alpha_mode_ != AlphaMode::Blend) continue;
        if (scene->camera_frustum.intersects(m.world_bounds)) {
            ++visible_transparent;
        } else {
            ++culled_transparent;
        }
    }
    if (visible_transparent == 0) {
        if (scene->stats) scene->stats->transparent_culled += culled_transparent;
        return;
    }

    struct PassData {
        fg::ImageHandle                            shadow_map;
        std::array<glm::mat4, kShadowCascadeCount> cascade_view_proj{};
        glm::vec4                                  cascade_splits{ 0.0f };
        glm::vec4                                  cascade_texel_sizes{ 0.0f };
        IBLData                                    ibl{};
    };

    graph.add_graphics_pass<PassData>(name(),
        [&](fg::GraphicsBuilder& builder, PassData& data) {
            if (const auto* shadow = blackboard.try_get<ShadowData>()) {
                data.shadow_map          = builder.read(shadow->shadow_map, rhi::ResourceUsage::FragmentShaderRead);
                data.cascade_view_proj   = shadow->cascade_view_proj;
                data.cascade_splits      = shadow->cascade_splits;
                data.cascade_texel_sizes = shadow->cascade_texel_sizes;
            }
            if (const auto* ibl = blackboard.try_get<IBLData>()) {
                data.ibl = *ibl;
            }

            const auto& main = blackboard.get<MainTargetData>();
            if (main.color) {
                builder.write_color(0, main.color, { .load = rhi::LoadOp::Load });
            }
            if (main.depth) {
                builder.read_depth(main.depth);
            }
        },
        [this, scene](const PassData& data, const fg::Resources& res, RenderContext& ctx) {
            auto& cmd = ctx.commands();
            const auto& render_data = scene->data;
            const glm::vec3 cam_pos = render_data.camera_.position_;

            std::vector<std::pair<float, const MeshDraw*>> sorted;
            for (const auto& m : scene->meshes) {
                if (m.material.alpha_mode_ != AlphaMode::Blend) continue;
                if (!scene->camera_frustum.intersects(m.world_bounds)) {
                    if (scene->stats) ++scene->stats->transparent_culled;
                    continue;
                }
                if (scene->stats) ++scene->stats->transparent_draws;
                const glm::vec3 diff = m.world_bounds.center() - cam_pos;
                sorted.emplace_back(glm::dot(diff, diff), &m);
            }
            std::stable_sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
                return a.first > b.first; // back-to-front
            });

            const auto& view = render_data.camera_.view_;
            ForwardSceneUBO scene_ubo{};
            scene_ubo.view_proj           = render_data.camera_.projection_ * view;
            scene_ubo.view_pos            = glm::vec4(cam_pos, 1.0f);
            scene_ubo.view_row2           = glm::vec4(view[0][2], view[1][2], view[2][2], view[3][2]);
            scene_ubo.ambient_color       = glm::vec4(srgb_to_linear(render_data.environment_.ambient_color_), 0.0f);
            scene_ubo.cascade_view_proj   = data.cascade_view_proj;
            scene_ubo.cascade_splits      = data.cascade_splits;
            scene_ubo.cascade_texel_sizes = data.cascade_texel_sizes;
            scene_ubo.shadow_params.x     = data.shadow_map ? 1.0f : 0.0f;

            if (render_data.directional_light_) {
                const auto& light         = *render_data.directional_light_;
                scene_ubo.dir_light_dir   = glm::vec4(glm::normalize(light.direction_), 1.0f);
                scene_ubo.dir_light_color = glm::vec4(srgb_to_linear(light.color_) * light.intensity_, 0.0f);
                scene_ubo.shadow_params.y = light.shadow_.depth_bias_;
                scene_ubo.shadow_params.z = light.shadow_.normal_bias_;
            } else {
                scene_ubo.dir_light_dir   = glm::vec4(0.0f, -1.0f, 0.0f, 0.0f);
                scene_ubo.dir_light_color = glm::vec4(0.0f);
            }

            const std::uint32_t point_count = static_cast<std::uint32_t>(
                std::min<std::size_t>(render_data.point_lights_.size(), kMaxPointLights));
            scene_ubo.shadow_params.w = static_cast<float>(point_count);
            for (std::uint32_t i = 0; i < point_count; ++i) {
                const auto& pl = render_data.point_lights_[i];
                scene_ubo.point_lights[i].position_range  = glm::vec4(pl.position_, pl.range_);
                scene_ubo.point_lights[i].color_intensity = glm::vec4(srgb_to_linear(pl.color_) * pl.intensity_, 0.0f);
            }

            const bool has_ibl = data.ibl.irradiance_view != nullptr &&
                                 data.ibl.prefilter_view != nullptr &&
                                 data.ibl.brdf_lut_view != nullptr;
            scene_ubo.ibl_params = {
                has_ibl ? 1.0f : 0.0f,
                render_data.environment_.ibl_intensity_,
                data.ibl.max_prefilter_lod,
                0.0f,
            };

            ctx.push_uniform(kSceneUboBinding, scene_ubo);

            if (data.shadow_map) {
                cmd.bind_sampled_image(kShadowMapSlot, res.sampled_view(data.shadow_map), *shadow_sampler_);
            }
            if (has_ibl) {
                cmd.bind_sampled_image(kIrradianceSlot, *data.ibl.irradiance_view, *ibl_cube_sampler_);
                cmd.bind_sampled_image(kPrefilterSlot,  *data.ibl.prefilter_view,  *ibl_cube_sampler_);
                cmd.bind_sampled_image(kBrdfLutSlot,    *data.ibl.brdf_lut_view,   *brdf_lut_sampler_);
            }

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

            for (const auto& [dist2, draw] : sorted) {
                const auto& m = *draw;
                if (m.index_count == 0) continue;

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
                    .normal_matrix     = m.normal_matrix,
                    .base_color_factor = m.material.base_color_factor_,
                    .pbr_factors       = glm::vec4(m.material.metallic_factor_, m.material.roughness_factor_,
                                                   m.material.normal_scale_, m.material.occlusion_strength_),
                    .emissive_alpha    = glm::vec4(m.material.emissive_factor_, m.material.alpha_cutoff_),
                    .flags             = glm::vec4(0.0f,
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
}

} // namespace vulchovy::render
