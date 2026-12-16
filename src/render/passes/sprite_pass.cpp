#include "render/passes/sprite_pass.h"

#include "render/render_blackboard.h"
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
    pipeline_desc_.blend = {
        .enabled   = true,
        .src_color = rhi::BlendFactor::SrcAlpha,
        .dst_color = rhi::BlendFactor::OneMinusSrcAlpha,
        .src_alpha = rhi::BlendFactor::One,
        .dst_alpha = rhi::BlendFactor::OneMinusSrcAlpha,
    };
    set_shaders(shaders::sprite_vert, shaders::sprite_frag);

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

void SpritePass::add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                              const std::shared_ptr<const ResolvedScene>& scene) {
    if (scene->sprites.empty()) return;

    std::uint32_t visible_sprites = 0;
    std::uint32_t culled_sprites  = 0;
    for (const auto& s : scene->sprites) {
        if (scene->camera_frustum.intersects(s.world_bounds)) {
            ++visible_sprites;
        } else {
            ++culled_sprites;
        }
    }
    if (visible_sprites == 0) {
        if (scene->stats) scene->stats->sprites_culled += culled_sprites;
        return;
    }

    struct PassData {};

    graph.add_graphics_pass<PassData>(name(),
        [&](fg::GraphicsBuilder& builder, PassData&) {
            const auto& main = blackboard.get<MainTargetData>();
            if (main.color) {
                builder.write_color(0, main.color, { .load = rhi::LoadOp::Load });
            }
            if (main.depth) {
                builder.read_depth(main.depth);
            }
        },
        [this, scene](const PassData&, const fg::Resources& res, RenderContext& ctx) {
            auto& cmd = ctx.commands();
            cmd.bind_pipeline(get_or_create_pipeline(ctx.device(), res.attachment_formats()));
            cmd.bind_vertex_buffer(0, quad_vertices_);
            cmd.bind_index_buffer(quad_indices_, rhi::IndexType::Uint16);

            const auto& render_data = scene->data;
            ctx.push_uniform(kCameraBinding, CameraUBO{
                render_data.camera_.projection_ * render_data.camera_.view_,
                glm::vec4(render_data.camera_.position_, 1.0f),
            });

            for (const auto& s : scene->sprites) {
                if (!scene->camera_frustum.intersects(s.world_bounds)) {
                    if (scene->stats) ++scene->stats->sprites_culled;
                    continue;
                }
                if (scene->stats) ++scene->stats->sprites_drawn;
                const Texture& texture = s.texture != nullptr ? *s.texture : *white_texture_;
                cmd.bind_sampled_image(kTextureSlot, texture.view(), texture.sampler());

                const glm::vec2 pivot_offset = s.pivot - glm::vec2(0.5f);
                const glm::mat4 model        = s.world_transform *
                    glm::translate(glm::mat4(1.0f), glm::vec3(-pivot_offset.x, -pivot_offset.y, 0.0f));

                ctx.push_uniform(kPerDrawBinding, SpritePerDrawUBO{
                    model,
                    s.color,
                    s.uv_rect,
                    s.flip,
                    {},
                });
                cmd.draw_indexed(static_cast<std::uint32_t>(std::size(kQuadIndices)));
            }
        });
}

} // namespace vulchovy::render
