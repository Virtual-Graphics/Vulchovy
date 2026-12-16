#include "render/passes/shadow_pass.h"

#include "render/culling.h"
#include "render/render_blackboard.h"
#include "render/resources/mesh_gpu.h"
#include "render/shaders/embedded_shaders.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <string>

namespace vulchovy::render {
namespace {

struct CascadeResult {
    std::array<glm::mat4, kShadowCascadeCount> view_proj{};
    glm::vec4                                  splits{ 0.0f };
    glm::vec4                                  texel_sizes{ 0.0f };
};

glm::vec3 unproject_ndc(const glm::mat4& inv_vp, const glm::vec3& ndc) {
    const glm::vec4 h = inv_vp * glm::vec4(ndc, 1.0f);
    if (std::abs(h.w) < 1e-6f) {
        return glm::vec3(h);
    }
    return glm::vec3(h) / h.w;
}

CascadeResult compute_cascades(const CameraData& camera, const DirectionalLight& light) {
    CascadeResult out{};

    const glm::mat4 vp = camera.projection_ * camera.view_;
    const float det    = glm::determinant(vp);
    const glm::mat4 inv_vp = std::abs(det) > 1e-12f ? glm::inverse(vp) : glm::mat4{ 1.0f };

    const std::array<glm::vec3, 4> near_ndc{
        glm::vec3{ -1.0f, -1.0f, -1.0f },
        glm::vec3{  1.0f, -1.0f, -1.0f },
        glm::vec3{  1.0f,  1.0f, -1.0f },
        glm::vec3{ -1.0f,  1.0f, -1.0f },
    };
    const std::array<glm::vec3, 4> far_ndc{
        glm::vec3{ -1.0f, -1.0f, 1.0f },
        glm::vec3{  1.0f, -1.0f, 1.0f },
        glm::vec3{  1.0f,  1.0f, 1.0f },
        glm::vec3{ -1.0f,  1.0f, 1.0f },
    };

    std::array<glm::vec3, 4> near_world{};
    std::array<glm::vec3, 4> far_world{};
    for (std::size_t i = 0; i < 4; ++i) {
        near_world[i] = unproject_ndc(inv_vp, near_ndc[i]);
        far_world[i]  = unproject_ndc(inv_vp, far_ndc[i]);
    }

    const float raw_near = -(camera.view_ * glm::vec4(near_world[0], 1.0f)).z;
    const float raw_far  = -(camera.view_ * glm::vec4(far_world[0], 1.0f)).z;
    const bool valid_depth_range = raw_far > raw_near + 1e-4f && raw_far > 0.0f;

    const float cam_near   = valid_depth_range ? std::max(raw_near, 0.01f) : 0.01f;
    const float cam_far    = valid_depth_range ? std::max(raw_far, cam_near + 0.1f) : std::max(light.shadow_.max_distance_, 1.0f);
    const float shadow_far = std::clamp(light.shadow_.max_distance_, cam_near + 0.1f, cam_far);
    const float lambda     = std::clamp(light.shadow_.cascade_lambda_, 0.0f, 1.0f);
    const float map_size   = static_cast<float>(std::max(light.shadow_.map_size_, 1u));
    const float extrusion  = std::max(light.shadow_.caster_extrusion_, 0.0f);

    const glm::vec3 direction = glm::length(light.direction_) > 1e-6f
                                    ? glm::normalize(light.direction_)
                                    : glm::vec3{ 0.0f, -1.0f, 0.0f };
    const glm::vec3 up = std::abs(glm::dot(direction, glm::vec3{ 0.0f, 1.0f, 0.0f })) > 0.99f
                             ? glm::vec3{ 0.0f, 0.0f, 1.0f }
                             : glm::vec3{ 0.0f, 1.0f, 0.0f };
    const glm::mat4 light_rot     = glm::lookAt(glm::vec3{ 0.0f }, direction, up);
    const glm::mat4 inv_light_rot = glm::inverse(light_rot);

    float prev_split = cam_near;
    for (std::uint32_t c = 0; c < kShadowCascadeCount; ++c) {
        const float p         = static_cast<float>(c + 1) / static_cast<float>(kShadowCascadeCount);
        const float log_split = cam_near * std::pow(shadow_far / cam_near, p);
        const float uni_split = cam_near + (shadow_far - cam_near) * p;
        const float split     = glm::mix(uni_split, log_split, lambda);
        out.splits[static_cast<int>(c)] = split;

        const float t0 = valid_depth_range ? (prev_split - raw_near) / (raw_far - raw_near) : 0.0f;
        const float t1 = valid_depth_range ? (split - raw_near) / (raw_far - raw_near) : 1.0f;
        prev_split     = split;

        std::array<glm::vec3, 8> corners{};
        glm::vec3 center{ 0.0f };
        for (std::size_t i = 0; i < 4; ++i) {
            corners[i]     = glm::mix(near_world[i], far_world[i], t0);
            corners[i + 4] = glm::mix(near_world[i], far_world[i], t1);
            center += corners[i] + corners[i + 4];
        }
        center /= 8.0f;

        float radius = 0.0f;
        for (const auto& corner : corners) {
            radius = std::max(radius, glm::length(corner - center));
        }
        // Quantize radius to avoid floating-point ortho size jitter during camera rotation.
        radius = std::max(std::ceil(radius * 16.0f) / 16.0f, 0.25f);

        const float texel_size = (2.0f * radius) / map_size;
        out.texel_sizes[static_cast<int>(c)] = texel_size;

        // Snap cascade center to the shadow-map texel grid in light space to eliminate edge shimmering.
        glm::vec3 center_ls = glm::vec3(light_rot * glm::vec4(center, 1.0f));
        center_ls.x         = std::floor(center_ls.x / texel_size) * texel_size;
        center_ls.y         = std::floor(center_ls.y / texel_size) * texel_size;
        const glm::vec3 snapped_center = glm::vec3(inv_light_rot * glm::vec4(center_ls, 1.0f));

        const glm::vec3 eye        = snapped_center - direction * (radius + extrusion);
        const glm::mat4 light_view = glm::lookAt(eye, snapped_center, up);
        const glm::mat4 light_proj = glm::ortho(-radius, radius, -radius, radius, 0.0f, 2.0f * radius + extrusion);
        out.view_proj[c]           = light_proj * light_view;
    }

    return out;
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
    const auto  cascades = compute_cascades(scene->data.camera_, light);

    fg::ImageHandle shadow_map{};
    for (std::uint32_t c = 0; c < kShadowCascadeCount; ++c) {
        struct CascadePassData {
            glm::mat4 light_view_proj;
        };

        const std::string pass_name = std::string(name()) + ".Cascade" + std::to_string(c);
        graph.add_graphics_pass<CascadePassData>(pass_name,
            [&, c](fg::GraphicsBuilder& builder, CascadePassData& data) {
                data.light_view_proj = cascades.view_proj[c];
                if (c == 0) {
                    shadow_map = builder.create_image("ShadowMap", {
                        .dimension    = rhi::ImageDimension::D2,
                        .format       = rhi::ImageFormat::D32Float,
                        .extent       = { map_size, map_size, 1 },
                        .array_layers = kShadowCascadeCount,
                    });
                }
                builder.write_depth(shadow_map, { .load = rhi::LoadOp::Clear, .clear = 1.0f },
                                    fg::subresource_layer(c));
            },
            [this, scene](const CascadePassData& data, const fg::Resources& res, RenderContext& ctx) {
                auto& cmd = ctx.commands();
                const auto formats       = res.attachment_formats();
                const auto light_frustum = Frustum::from_view_projection(data.light_view_proj);
                ctx.push_uniform(kSceneBinding, ShadowSceneUBO{ data.light_view_proj });

                rhi::GraphicsPipeline* back_cull_pipeline = nullptr;
                rhi::GraphicsPipeline* no_cull_pipeline   = nullptr;
                rhi::GraphicsPipeline* bound_pipeline     = nullptr;
                const MeshGPU*         bound_mesh         = nullptr;
                const Texture*         bound_base_color   = nullptr;

                for (const auto& m : scene->meshes) {
                    if (m.material.alpha_mode_ == AlphaMode::Blend || m.index_count == 0) continue;
                    if (!light_frustum.intersects(m.world_bounds)) {
                        if (scene->stats) ++scene->stats->shadow_culled;
                        continue;
                    }
                    if (scene->stats) ++scene->stats->shadow_draws;

                    rhi::GraphicsPipeline*& target_pipeline = m.material.double_sided_ ? no_cull_pipeline : back_cull_pipeline;
                    if (!target_pipeline) {
                        const auto cull = m.material.double_sided_ ? rhi::CullMode::None : rhi::CullMode::Back;
                        target_pipeline = &get_or_create_pipeline(ctx.device(), formats, cull);
                    }
                    if (bound_pipeline != target_pipeline) {
                        cmd.bind_pipeline(*target_pipeline);
                        bound_pipeline = target_pipeline;
                    }

                    const bool is_mask = m.material.alpha_mode_ == AlphaMode::Mask;
                    if ((is_mask || bound_base_color == nullptr) && bound_base_color != m.material.base_color_texture_) {
                        cmd.bind_sampled_image(kBaseColorSlot, m.material.base_color_texture_->view(),
                                               m.material.base_color_texture_->sampler());
                        bound_base_color = m.material.base_color_texture_;
                    }

                    ctx.push_uniform(kPerDrawBinding, ShadowPerDrawUBO{
                        m.world_transform,
                        glm::vec4(is_mask ? 1.0f : 0.0f,
                                  m.material.alpha_cutoff_,
                                  m.material.base_color_factor_.a,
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

    blackboard.set<ShadowData>(ShadowData{
        .shadow_map          = shadow_map,
        .cascade_view_proj   = cascades.view_proj,
        .cascade_splits      = cascades.splits,
        .cascade_texel_sizes = cascades.texel_sizes,
    });
}

} // namespace vulchovy::render
