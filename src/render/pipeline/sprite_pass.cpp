#include "render/pipeline/sprite_pass.h"

#include "rhi/device.h"
#include "render/render_data.h"
#include "render/resources/texture.h"
#include "render/shaders/embedded_shaders.h"

#include <cstddef>
#include <cstdint>
#include <glm/gtc/matrix_transform.hpp>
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
constexpr std::uint32_t kTextureSlot    = 0;
constexpr std::uint16_t kQuadIndices[]{ 0, 1, 2, 2, 3, 0 };

} // namespace

SpritePass::SpritePass(rhi::Device& device) {
    pipeline_desc_.vertex_layout = {
        .bindings   = { { 0, sizeof(SpriteVertex) } },
        .attributes = {
            { 0, 0, rhi::VertexFormat::Float32x2, offsetof(SpriteVertex, position_) },
            { 1, 0, rhi::VertexFormat::Float32x2, offsetof(SpriteVertex, uv_) },
        },
    };
    pipeline_desc_.depth = { .test = true, .write = false };
    pipeline_desc_.blend = { .enabled    = true,
                             .src_color  = rhi::BlendFactor::SrcAlpha,
                             .dst_color  = rhi::BlendFactor::OneMinusSrcAlpha,
                             .src_alpha  = rhi::BlendFactor::One,
                             .dst_alpha  = rhi::BlendFactor::OneMinusSrcAlpha };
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

    const std::uint8_t white[4]{ 255, 255, 255, 255 };
    white_texture_ = Texture::create_rgba8_2d(device, 1, 1, white);
}

void SpritePass::prepare(PassContext& ctx) {
    begin_output(ctx, {}, {});
    bind_pipeline(ctx);
    ctx.commands_.bind_vertex_buffer(0, quad_vertices_);
    ctx.commands_.bind_index_buffer(quad_indices_, rhi::IndexType::Uint16);

    ctx.render_.push_uniform(kCameraBinding, CameraUBO{
        ctx.data_.camera_.projection_ * ctx.data_.camera_.view_,
        glm::vec4(ctx.data_.camera_.position_, 1.0f)
    });
}

void SpritePass::draw(PassContext& ctx, const SpriteDraw& s) {
    const Texture& texture = s.texture != nullptr ? *s.texture : *white_texture_;
    ctx.commands_.bind_sampled_image(kTextureSlot, texture.view(), texture.sampler());

    const glm::vec2 pivot_offset = s.pivot - glm::vec2(0.5f);
    const glm::mat4 model = s.world_transform *
        glm::translate(glm::mat4(1.0f), glm::vec3(-pivot_offset.x, -pivot_offset.y, 0.0f));

    ctx.render_.push_uniform(kPerDrawBinding, SpritePerDrawUBO{
        model,
        s.color,
        s.uv_rect,
        s.flip,
        {},
    });
    ctx.commands_.draw_indexed(static_cast<std::uint32_t>(std::size(kQuadIndices)));
}

} // namespace vulchovy::render
