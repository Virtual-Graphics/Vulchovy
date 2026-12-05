#include "render/pipeline/shadow_pass.h"

#include "rhi/device.h"
#include "rhi/log.h"
#include "render/render_data.h"
#include "render/resources/mesh_gpu.h"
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

struct alignas(16) ShadowSceneUBO {
    glm::mat4 light_view_proj;
};

struct alignas(16) ShadowPerDrawUBO {
    glm::mat4 model;
};

constexpr std::uint32_t kSceneBinding   = 0;
constexpr std::uint32_t kPerDrawBinding = 1;

} // namespace

ShadowPass::ShadowPass(rhi::Device& device) : device_(device) {
    pipeline_desc_.vertex_layout = mesh_vertex_layout();
    pipeline_desc_.depth = { .test = true, .write = true };
    pipeline_desc_.polygon_offset = { .enabled = true, .factor = 2.0f, .units = 4.0f };
    load_shaders(device, shaders::shadow_vert, shaders::shadow_frag);

    shadow_sampler_ = device.create_sampler({ .address_u = rhi::AddressMode::ClampToEdge,
                                               .address_v = rhi::AddressMode::ClampToEdge,
                                               .address_w = rhi::AddressMode::ClampToEdge,
                                               .compare   = rhi::CompareOp::LessEqual });
    scene_buf_    = device.create_buffer({ sizeof(ShadowSceneUBO),   rhi::BufferUsage::Uniform });
    per_draw_buf_ = device.create_buffer({ sizeof(ShadowPerDrawUBO), rhi::BufferUsage::Uniform });
}

ShadowPass::~ShadowPass() = default;

bool ShadowPass::enabled(const RenderData& data) const {
    return data.directional_light_ && data.directional_light_->shadow_.enabled_;
}

void ShadowPass::ensure_target(std::uint32_t map_size) {
    if (target_) {
        if (target_->attachments().width == map_size) {
            return;
        }
        target_->resize(map_size, map_size);
    } else {
        // 深度附件和采样视图共享同一张 D32Float 图像。
        target_.emplace(device_, RenderTarget::Spec{
            .width = map_size,
            .height = map_size,
            .color_format = std::nullopt,
            .depth_format = rhi::ImageFormat::D32Float,
            .sample_depth = true,
            .debug_name = "shadow map",
        });
    }
    rhi::log::debug("Shadow map created: {}x{}", map_size, map_size);
}

void ShadowPass::prepare(PassContext& ctx) {
    const auto& light = *ctx.data_.directional_light_;

    ensure_target(light.shadow_.map_size_);
    ctx.light_view_proj_ = light_view_projection(light);
    ctx.shadow_map_.emplace(target_->sampled_depth_view(), shadow_sampler_);

    const ShadowSceneUBO scene{ ctx.light_view_proj_ };
    device_.upload_buffer(*scene_buf_, std::as_bytes(std::span{ &scene, 1 }));

    const auto& output = target_->attachments();
    ctx.commands_.begin_rendering({ .width  = output.width,
                                    .height = output.height,
                                    .depth  = rhi::RenderingAttachment<rhi::DepthAttachmentOps>{
                                        output.depth, { .load = rhi::LoadOp::Clear, .clear = 1.0f } },
                                    .debug_name = name() });
    bind_pipeline(ctx);
    ctx.commands_.bind_uniform_buffer(kSceneBinding, *scene_buf_);
}

void ShadowPass::draw(PassContext& ctx, const DrawItem& item) {
    if (item.kind_ != RenderItemKind::Mesh) {
        return;
    }

    const ShadowPerDrawUBO per_draw{ item.world_transform_ };
    ctx.commands_.update_buffer(*per_draw_buf_, std::as_bytes(std::span{ &per_draw, 1 }));
    ctx.commands_.bind_uniform_buffer(kPerDrawBinding, *per_draw_buf_);
    draw_mesh(ctx.commands_, *item.mesh_);
}

} // namespace vulchovy::render
