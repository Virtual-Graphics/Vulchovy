#include "render/pipeline/sprite_pass.h"

#include "rhi/device.h"
#include "render/render_data.h"
#include "render/shaders/embedded_shaders.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <glm/gtc/matrix_transform.hpp>
#include <iterator>
#include <span>

namespace vulchovy::render {
namespace {

struct alignas(16) CameraUBO {
    glm::mat4 view_proj;
    glm::vec4 position;
};

struct alignas(16) SpritePerDrawUBO {
    glm::mat4 model;
    glm::vec4 color;
    glm::vec4 uv_rect;
    glm::vec2 flip;
    glm::vec2 _pad;
};

struct SpriteVertex {
    glm::vec2 position_;
    glm::vec2 uv_;
};

constexpr std::uint32_t kCameraBinding  = 0;
constexpr std::uint32_t kPerDrawBinding = 1;
constexpr std::uint32_t kTextureSlot     = 0;
constexpr std::uint16_t kQuadIndices[]{ 0, 1, 2, 2, 3, 0 };

} // namespace

SpritePass::SpritePass(rhi::Device& device) : device_(device) {
    pipeline_desc_.vertex_layout = {
        .bindings    = { { 0, sizeof(SpriteVertex) } },
        .attributes  = {
            { 0, 0, rhi::VertexFormat::Float32x2, offsetof(SpriteVertex, position_) },
            { 1, 0, rhi::VertexFormat::Float32x2, offsetof(SpriteVertex, uv_) },
        },
    };
    pipeline_desc_.depth = { .test = true, .write = false };
    pipeline_desc_.blend = { .enabled = true,
                              .src_color = rhi::BlendFactor::SrcAlpha,
                              .dst_color = rhi::BlendFactor::OneMinusSrcAlpha,
                              .src_alpha = rhi::BlendFactor::One,
                              .dst_alpha = rhi::BlendFactor::OneMinusSrcAlpha };
    load_shaders(device, shaders::sprite_vert, shaders::sprite_frag);

    const SpriteVertex vertices[]{
        { { -0.5f, -0.5f }, { 0.0f, 0.0f } },
        {  { 0.5f, -0.5f }, { 1.0f, 0.0f } },
        {   { 0.5f, 0.5f }, { 1.0f, 1.0f } },
        {  { -0.5f, 0.5f }, { 0.0f, 1.0f } },
    };
    const auto vertex_bytes = std::as_bytes(std::span{ vertices });
    const auto index_bytes  = std::as_bytes(std::span{ kQuadIndices });
    quad_vertices_ = device.create_buffer({ .size_bytes = vertex_bytes.size(), .usage = rhi::BufferUsage::Vertex });
    quad_indices_  = device.create_buffer({ .size_bytes = index_bytes.size(),  .usage = rhi::BufferUsage::Index });
    device.upload_buffer(*quad_vertices_, vertex_bytes);
    device.upload_buffer(*quad_indices_, index_bytes);

    camera_buf_   = device.create_buffer({ sizeof(CameraUBO),        rhi::BufferUsage::Uniform });
    per_draw_buf_ = device.create_buffer({ sizeof(SpritePerDrawUBO), rhi::BufferUsage::Uniform });

    const std::uint8_t white[4]{ 255, 255, 255, 255 };
    white_texture_ = Texture::create_rgba8_2d(device, 1, 1, white);
}

bool SpritePass::enabled(const RenderData& data) const {
    return std::any_of(data.items_.begin(), data.items_.end(),
                       [](const RenderItem& item) { return item.kind_ == RenderItemKind::Sprite; });
}

void SpritePass::prepare(PassContext& ctx) {
    begin_output(ctx, {}, {});
    bind_pipeline(ctx);
    ctx.commands_.bind_vertex_buffer(0, quad_vertices_);
    ctx.commands_.bind_index_buffer(quad_indices_, rhi::IndexType::Uint16);

    const CameraUBO camera{
        ctx.data_.camera_.projection_ * ctx.data_.camera_.view_,
        glm::vec4(ctx.data_.camera_.position_, 1.0f)
    };
    device_.upload_buffer(*camera_buf_, std::as_bytes(std::span{ &camera, 1 }));
    ctx.commands_.bind_uniform_buffer(kCameraBinding, *camera_buf_);
}

void SpritePass::draw(PassContext& ctx, const DrawItem& item) {
    if (item.kind_ != RenderItemKind::Sprite) {
        return;
    }

    const Sprite& sprite         = item.sprite_;
    const glm::vec2 pivot_offset = sprite.pivot_ - glm::vec2(0.5f);
    const glm::mat4 model = item.world_transform_ *
        glm::translate(glm::mat4(1.0f), glm::vec3(-pivot_offset.x, -pivot_offset.y, 0.0f));

    const Texture& texture = sprite.texture_ != nullptr ? *sprite.texture_ : *white_texture_;
    ctx.commands_.bind_sampled_image(kTextureSlot, texture.view(), texture.sampler());

    const SpritePerDrawUBO per_draw{
        model,
        sprite.color_,
        sprite.uv_rect_,
        glm::vec2(sprite.flip_x_ ? 1.0f : 0.0f, sprite.flip_y_ ? 1.0f : 0.0f),
        {},
    };
    ctx.commands_.update_buffer(*per_draw_buf_, std::as_bytes(std::span{ &per_draw, 1 }));
    ctx.commands_.bind_uniform_buffer(kPerDrawBinding, *per_draw_buf_);
    ctx.commands_.draw_indexed(static_cast<std::uint32_t>(std::size(kQuadIndices)));
}

} // namespace vulchovy::render
