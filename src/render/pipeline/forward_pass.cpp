#include "render/pipeline/forward_pass.h"

#include "rhi/device.h"
#include "render/render_data.h"
#include "render/resources/material.h"
#include "render/resources/mesh_gpu.h"
#include "render/resources/texture.h"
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

constexpr std::uint32_t kCameraBinding   = 0;
constexpr std::uint32_t kSceneBinding    = 1;
constexpr std::uint32_t kPerDrawBinding  = 2;
constexpr std::uint32_t kShadowMapSlot   = 0;

} // namespace

ForwardPass::ForwardPass(rhi::Device& device) : device_(device) {
    pipeline_desc_.vertex_layout = mesh_vertex_layout();    pipeline_desc_.depth = { .test = true, .write = true };
    load_shaders(device, shaders::blinn_phong_vert, shaders::blinn_phong_frag);

    camera_buf_   = device.create_buffer({ sizeof(CameraUBO),  rhi::BufferUsage::Uniform });
    scene_buf_    = device.create_buffer({ sizeof(SceneUBO),   rhi::BufferUsage::Uniform });
    per_draw_buf_ = device.create_buffer({ sizeof(PerDrawUBO), rhi::BufferUsage::Uniform });
}

void ForwardPass::prepare(PassContext& ctx) {
    begin_output(ctx, { .load = rhi::LoadOp::Clear, .clear = ctx.data_.environment_.clear_color_ },
                      { .load = rhi::LoadOp::Clear, .clear = 1.0f });
    bind_pipeline(ctx);

    const CameraUBO camera{
        ctx.data_.camera_.projection_ * ctx.data_.camera_.view_,
        glm::vec4(ctx.data_.camera_.position_, 1.0f)
    };
    device_.upload_buffer(*camera_buf_, std::as_bytes(std::span{ &camera, 1 }));
    ctx.commands_.bind_uniform_buffer(kCameraBinding, *camera_buf_);

    upload_scene(ctx);
    ctx.commands_.bind_uniform_buffer(kSceneBinding, *scene_buf_);

    if (ctx.shadow_map_) {
        ctx.commands_.bind_sampled_image(kShadowMapSlot, ctx.shadow_map_->view(), ctx.shadow_map_->sampler());
    }
}

void ForwardPass::upload_scene(PassContext& ctx) {
    SceneUBO scene{};
    scene.ambient_color = glm::vec4(ctx.data_.environment_.ambient_color_, 0.0f);
    scene.light_view_proj = ctx.light_view_proj_;
    scene.shadow_enabled = ctx.shadow_map_ ? 1.0f : 0.0f;

    if (ctx.data_.directional_light_) {
        const auto& light = *ctx.data_.directional_light_;
        scene.light_direction = glm::vec4(glm::normalize(light.direction_), 0.0f);
        scene.light_color     = glm::vec4(light.color_ * light.intensity_, 0.0f);
        const auto& shadow    = light.shadow_;
        scene.shadow_depth_bias  = shadow.depth_bias_;
        scene.shadow_normal_bias = shadow.normal_bias_;
    } else {
        scene.light_direction = glm::vec4(0.0f, -1.0f, 0.0f, 0.0f);
        scene.light_color     = glm::vec4(0.0f);
    }

    device_.upload_buffer(*scene_buf_, std::as_bytes(std::span{ &scene, 1 }));
}

void ForwardPass::draw(PassContext& ctx, const DrawItem& item) {
    if (item.kind_ != RenderItemKind::Mesh) return;

    const Material& mat = *item.material_;
    const PerDrawUBO per_draw{
        item.world_transform_,
        glm::mat4(glm::transpose(glm::inverse(glm::mat3(item.world_transform_)))),
        glm::vec4(mat.diffuse_, 0.0f),
        glm::vec4(mat.specular_, mat.shininess_),
    };

    ctx.commands_.update_buffer(*per_draw_buf_, std::as_bytes(std::span{ &per_draw, 1 }));
    ctx.commands_.bind_uniform_buffer(kPerDrawBinding, *per_draw_buf_);
    draw_mesh(ctx.commands_, *item.mesh_);
}

} // namespace vulchovy::render
