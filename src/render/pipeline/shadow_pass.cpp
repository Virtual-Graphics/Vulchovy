#include "render/pipeline/shadow_pass.h"

#include "rhi/device.h"
#include "rhi/log.h"
#include "rhi/opengl/command.h"
#include "render/render_data.h"
#include "render/resources/mesh_gpu.h"
#include "render/resources/texture.h"
#include "render/shaders/embedded_shaders.h"
#include <glm/gtc/matrix_transform.hpp>

namespace vulchovy::render {
namespace {

glm::mat4 light_view_projection(const DirectionalLight& light) {
    const float distance = light.shadow_.far_ * 0.5f;
    const glm::vec3 direction = glm::normalize(light.direction_);
    const glm::vec3 center = light.shadow_.center_;
    const glm::vec3 eye = center - direction * distance;

    const glm::vec3 up = std::abs(glm::dot(direction, glm::vec3{ 0.0f, 1.0f, 0.0f })) > 0.99f
                                 ? glm::vec3{ 0.0f, 0.0f, 1.0f }
                                 : glm::vec3{ 0.0f, 1.0f, 0.0f };

    const glm::mat4 view = glm::lookAt(eye, center, up);
    const float extent = light.shadow_.extent_;
    const glm::mat4 projection = glm::ortho(-extent, extent, -extent, extent, light.shadow_.near_, light.shadow_.far_);
    return projection * view;
}

} // namespace

ShadowPass::ShadowPass(rhi::Device& device)
        : Pass({ .depth_test = true,
              .depth_write = true,
              .cull = false,
              .polygon_offset = true,
              .polygon_offset_factor = 2.0f,
              .polygon_offset_units = 4.0f }), device_(device) {
    load_shaders(shaders::shadow_vert, shaders::shadow_frag);
    shadow_sampler_ = device_.create_sampler({ .address_u = rhi::AddressMode::ClampToEdge,
                                              .address_v = rhi::AddressMode::ClampToEdge,
                                              .address_w = rhi::AddressMode::ClampToEdge,
                                              .compare = rhi::CompareOp::LessEqual });
}

ShadowPass::~ShadowPass() = default;

bool ShadowPass::enabled(const RenderData& data) const {
    return data.directional_light_ && data.directional_light_->shadow_.enabled_;
}

void ShadowPass::ensure_target(std::uint32_t map_size) {
    if (target_ && map_size_ == map_size) {
        return;
    }

    auto target = device_.create_render_target({ .width = map_size,
                                                .height = map_size,
                                                .color_format = std::nullopt,
                                                .depth_format = rhi::ImageFormat::D32Float,
                                                .debug_name = "shadow map" });
    auto texture = std::make_unique<Texture>(target->depth_view(), shadow_sampler_);
    shadow_texture_ = std::move(texture);
    target_ = std::move(target);
    map_size_ = map_size;
    rhi::log::debug("Shadow map created: {}x{}", map_size, map_size);
}

void ShadowPass::prepare(PassContext& ctx) {
    const auto& light = *ctx.data_.directional_light_;

    ensure_target(light.shadow_.map_size_);
    ctx.light_view_proj_ = light_view_projection(light);
    ctx.shadow_map_ = shadow_texture_.get();

    target_->bind();
    bind_pipeline();
    target_->clear(glm::vec4{}, 1.0f);

    program_.set("u_light_view_proj", ctx.light_view_proj_);
}

void ShadowPass::draw(PassContext& ctx, const DrawItem& item) {
    if (item.kind_ != RenderItemKind::Mesh) return;

    program_.set("u_model", item.world_transform_);
    rhi::gl::Command::draw_indexed(item.mesh_->vertex_array());
}

void ShadowPass::finish(PassContext& ctx) {}

} // namespace vulchovy::render
