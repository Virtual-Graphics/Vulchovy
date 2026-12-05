#include "render/pipeline/sprite_pass.h"

#include "render/render_data.h"
#include "render/shaders/embedded_shaders.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>
#include <vector>

namespace vulchovy::render {
namespace {
struct alignas(16) CameraUBO {
    glm::mat4 view_proj_;
    glm::vec4 position_;
};

struct SpriteVertex {
    glm::vec2 position_;
    glm::vec2 uv_;
};

constexpr std::uint32_t kTextureUnit = 0;
} // namespace

SpritePass::SpritePass(rhi::Device& device)
        : Pass({ .depth_test  = true,
                 .depth_write = false,
                 .cull        = false,
                 .blend       = true,
                 .src_rgb     = rhi::gl::PipelineState::BlendFactor::SrcAlpha,
                 .dst_rgb     = rhi::gl::PipelineState::BlendFactor::OneMinusSrcAlpha,
                 .src_alpha   = rhi::gl::PipelineState::BlendFactor::One,
                 .dst_alpha   = rhi::gl::PipelineState::BlendFactor::OneMinusSrcAlpha }) {
    load_shaders(shaders::sprite_vert, shaders::sprite_frag);
    program_.bind_uniform_block("CameraBlock", 0);
    camera_ubo_.set_data(CameraUBO{ glm::mat4(1.0f), glm::vec4() }, 0);

    const std::vector<SpriteVertex> vertices{
        { { -0.5f, -0.5f }, { 0.0f, 0.0f } },
        {  { 0.5f, -0.5f }, { 1.0f, 0.0f } },
        {   { 0.5f, 0.5f }, { 1.0f, 1.0f } },
        {  { -0.5f, 0.5f }, { 0.0f, 1.0f } },
    };
    const std::vector<std::uint32_t> indices{ 0, 1, 2, 2, 3, 0 };

    quad_vertices_.set_data(vertices);
    quad_indices_.set_data(indices, rhi::gl::IndexBuffer::Type::Uint32);

    const rhi::gl::VertexLayout layout{
        {
            { 0, 2, GL_FLOAT, GL_FALSE, offsetof(SpriteVertex, position_) },
            { 1, 2, GL_FLOAT, GL_FALSE, offsetof(SpriteVertex, uv_) },
        },
        sizeof(SpriteVertex)
    };
    quad_vertex_array_.set_vertex_buffer(quad_vertices_, layout);
    quad_vertex_array_.set_index_buffer(quad_indices_);

    const std::uint8_t white[4]{ 255, 255, 255, 255 };
    white_texture_ = Texture::create_rgba8_2d(device, 1, 1, white);
}

bool SpritePass::enabled(const RenderData& data) const {
    return std::any_of(data.items_.begin(), data.items_.end(), [](const RenderItem& item) { return item.kind_ == RenderItemKind::Sprite; });
}

void SpritePass::prepare(PassContext& ctx) {
    begin_output(ctx, {}, {});
    bind_pipeline(ctx);

    const CameraUBO camera{ ctx.data_.camera_.projection_ * ctx.data_.camera_.view_, glm::vec4(ctx.data_.camera_.position_, 1.0f) };
    ctx.commands_.update_uniform_buffer(camera_ubo_, 0, camera);
    ctx.commands_.set_uniform(program_, "u_texture", static_cast<int>(kTextureUnit));
}

void SpritePass::draw(PassContext& ctx, const DrawItem& item) {
    if (item.kind_ != RenderItemKind::Sprite) {
        return;
    }

    const Sprite& sprite         = item.sprite_;
    const glm::vec2 pivot_offset = sprite.pivot_ - glm::vec2(0.5f);
    const glm::mat4 model = item.world_transform_ * glm::translate(glm::mat4(1.0f), glm::vec3(-pivot_offset.x, -pivot_offset.y, 0.0f));

    const Texture& texture = sprite.texture_ != nullptr ? *sprite.texture_ : *white_texture_;
    auto& commands = ctx.commands_;
    commands.bind_sampled_image(kTextureUnit, texture.view(), texture.sampler());
    commands.set_uniform(program_, "u_model", model);
    commands.set_uniform(program_, "u_color", sprite.color_);
    commands.set_uniform(program_, "u_uv_rect", sprite.uv_rect_);
    commands.set_uniform(program_, "u_flip", glm::vec2(sprite.flip_x_ ? 1.0f : 0.0f, sprite.flip_y_ ? 1.0f : 0.0f));
    commands.draw_indexed(quad_vertex_array_);
}

} // namespace vulchovy::render
