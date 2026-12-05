#include "render/pipeline/forward_pass.h"

#include "render/render_data.h"
#include "render/resources/mesh_gpu.h"
#include "render/resources/texture.h"
#include "render/shaders/embedded_shaders.h"

namespace vulchovy::render {
namespace {
struct alignas(16) CameraUBO {
    glm::mat4 view_proj_;
    glm::vec4 position_;
};

constexpr std::uint32_t kShadowMapUnit = 0;
} // namespace

ForwardPass::ForwardPass() : Pass({ .depth_test = true }) {
    load_shaders(shaders::blinn_phong_vert, shaders::blinn_phong_frag);
    program_.bind_uniform_block("CameraBlock", 0);
    camera_ubo_.set_data(CameraUBO{ glm::mat4(1.0f), glm::vec4() }, 0);
}

void ForwardPass::prepare(PassContext& ctx) {
    begin_output(ctx, { .load = rhi::LoadOp::Clear, .clear = ctx.data_.environment_.clear_color_ },
                      { .load = rhi::LoadOp::Clear, .clear = 1.0f });
    bind_pipeline(ctx);
    auto& commands = ctx.commands_;

    const CameraUBO camera_ubo{ ctx.data_.camera_.projection_ * ctx.data_.camera_.view_, glm::vec4(ctx.data_.camera_.position_, 1.0f) };
    commands.update_uniform_buffer(camera_ubo_, 0, camera_ubo);

    commands.set_uniform(program_, "u_ambient_color", ctx.data_.environment_.ambient_color_);
    commands.set_uniform(program_, "u_light_view_proj", ctx.light_view_proj_);

    if (ctx.shadow_map_) {
        commands.bind_sampled_image(kShadowMapUnit, ctx.shadow_map_->view(), ctx.shadow_map_->sampler());
        commands.set_uniform(program_, "u_shadow_map", static_cast<int>(kShadowMapUnit));
        commands.set_uniform(program_, "u_shadow_enabled", 1);
        const auto& shadow = ctx.data_.directional_light_->shadow_;
        commands.set_uniform(program_, "u_shadow_depth_bias", shadow.depth_bias_);
        commands.set_uniform(program_, "u_shadow_normal_bias", shadow.normal_bias_);
    } else {
        commands.set_uniform(program_, "u_shadow_enabled", 0);
    }

    set_light(ctx);
}

void ForwardPass::set_light(PassContext& ctx) {
    if (ctx.data_.directional_light_) {
        const auto& light = *ctx.data_.directional_light_;
        ctx.commands_.set_uniform(program_, "u_light_direction", glm::normalize(light.direction_));
        ctx.commands_.set_uniform(program_, "u_light_color", light.color_ * light.intensity_);
    } else {
        ctx.commands_.set_uniform(program_, "u_light_direction", glm::vec3(0.0f, -1.0f, 0.0f));
        ctx.commands_.set_uniform(program_, "u_light_color", glm::vec3(0.0f));
    }
}

void ForwardPass::draw(PassContext& ctx, const DrawItem& item) {
    if (item.kind_ != RenderItemKind::Mesh) return;

    const Material& material = *item.material_;
    auto& commands = ctx.commands_;
    commands.set_uniform(program_, "u_model", item.world_transform_);
    commands.set_uniform(program_, "u_normal_matrix", glm::transpose(glm::inverse(glm::mat3(item.world_transform_))));
    commands.set_uniform(program_, "u_diffuse", material.diffuse_);
    commands.set_uniform(program_, "u_specular", material.specular_);
    commands.set_uniform(program_, "u_shininess", material.shininess_);
    commands.draw_indexed(item.mesh_->vertex_array());
}

} // namespace vulchovy::render
