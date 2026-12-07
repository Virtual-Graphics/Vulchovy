#include "render/passes/forward_pass.h"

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

struct alignas(16) SceneUBO {
    glm::vec4 ambient_color;
    glm::vec4 light_direction;
    glm::vec4 light_color;
    glm::mat4 light_view_proj;
    float shadow_enabled;
    float shadow_depth_bias;
    float shadow_normal_bias;
    float _pad0;
};

struct alignas(16) PerDrawUBO {
    glm::mat4 model;
    glm::mat4 normal_matrix;      // mat3 stored in a mat4; last row zeros
    glm::vec4 diffuse;
    glm::vec4 specular_shininess; // xyz = specular, w = shininess
};

constexpr std::uint32_t kCameraBinding  = 0;
constexpr std::uint32_t kSceneBinding   = 1;
constexpr std::uint32_t kPerDrawBinding = 2;
constexpr std::uint32_t kShadowMapSlot  = 0;

} // namespace

ForwardPass::ForwardPass(rhi::Device& device) {
    pipeline_desc_.vertex_layout = mesh_vertex_layout();
    pipeline_desc_.depth         = { .test = true, .write = true };
    set_shaders(shaders::blinn_phong_vert, shaders::blinn_phong_frag);

    shadow_sampler_ = device.create_sampler({
        .address_u = rhi::AddressMode::ClampToEdge,
        .address_v = rhi::AddressMode::ClampToEdge,
        .address_w = rhi::AddressMode::ClampToEdge,
        .compare   = rhi::CompareOp::LessEqual,
    });
}

void ForwardPass::add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                               const std::shared_ptr<const ResolvedScene>& scene) {
    struct PassData {
        fg::ImageHandle shadow_map;
        glm::mat4       light_view_proj{ 1.0f };
    };

    graph.add_graphics_pass<PassData>(name(),
        [&](fg::GraphicsBuilder& builder, PassData& data) {
            if (const auto* shadow = blackboard.try_get<ShadowData>()) {
                data.shadow_map      = builder.read(shadow->shadow_map, rhi::ResourceUsage::FragmentShaderRead);
                data.light_view_proj = shadow->light_view_proj;
            }

            const auto& main = blackboard.get<MainTargetData>();
            if (main.color) {
                builder.write_color(0, main.color, {
                    .load  = rhi::LoadOp::Clear,
                    .clear = scene->data.environment_.clear_color_,
                });
            }
            if (main.depth) {
                builder.write_depth(main.depth, { .load = rhi::LoadOp::Clear, .clear = 1.0f });
            }
        },
        [this, scene](const PassData& data, const fg::Resources& res, RenderContext& ctx) {
            auto& cmd = ctx.commands();
            cmd.bind_pipeline(get_or_create_pipeline(ctx.device(), res.attachment_formats()));

            const auto& render_data = scene->data;
            ctx.push_uniform(kCameraBinding, CameraUBO{
                render_data.camera_.projection_ * render_data.camera_.view_,
                glm::vec4(render_data.camera_.position_, 1.0f),
            });

            SceneUBO ubo{};
            ubo.ambient_color   = glm::vec4(render_data.environment_.ambient_color_, 0.0f);
            ubo.light_view_proj = data.light_view_proj;
            ubo.shadow_enabled  = data.shadow_map ? 1.0f : 0.0f;

            if (render_data.directional_light_) {
                const auto& light      = *render_data.directional_light_;
                ubo.light_direction    = glm::vec4(glm::normalize(light.direction_), 0.0f);
                ubo.light_color        = glm::vec4(light.color_ * light.intensity_, 0.0f);
                ubo.shadow_depth_bias  = light.shadow_.depth_bias_;
                ubo.shadow_normal_bias = light.shadow_.normal_bias_;
            } else {
                ubo.light_direction = glm::vec4(0.0f, -1.0f, 0.0f, 0.0f);
                ubo.light_color     = glm::vec4(0.0f);
            }
            ctx.push_uniform(kSceneBinding, ubo);

            if (data.shadow_map) {
                cmd.bind_sampled_image(kShadowMapSlot, res.sampled_view(data.shadow_map), *shadow_sampler_);
            }

            for (const auto& m : scene->meshes) {
                ctx.push_uniform(kPerDrawBinding, PerDrawUBO{
                    m.world_transform,
                    glm::mat4(glm::transpose(glm::inverse(glm::mat3(m.world_transform)))),
                    glm::vec4(m.material->albedo_, 0.0f),
                    glm::vec4(glm::vec3(1.0f - m.material->roughness_), std::max(2.0f, (1.0f - m.material->roughness_) * 64.0f)),
                });
                draw_mesh(cmd, *m.mesh);
            }
        });
}

} // namespace vulchovy::render
