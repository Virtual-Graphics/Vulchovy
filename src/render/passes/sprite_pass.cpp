#include "render/passes/sprite_pass.h"

#include "render/render_blackboard.h"
#include "render/resources/texture.h"
#include "render/shaders/embedded_shaders.h"
#include "rhi/device.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vulchovy::render {
namespace {

struct alignas(16) CameraUBO {
    glm::mat4 view_proj;
    glm::vec4 position;
};

struct SpriteVertex {
    glm::vec3 position; // world-space position
    glm::vec4 color;    // linear RGBA tint
    glm::vec3 uv_tex;   // xy = mapped UV, z = texture slot [0..kMaxTextureSlots - 1]
};

constexpr std::uint32_t kCameraBinding      = 0;
constexpr std::uint32_t kInitialSpriteCap   = 256;

} // namespace

SpritePass::SpritePass(rhi::Device& device) {
    pipeline_desc_.vertex_layout = {
        .bindings   = { { 0, sizeof(SpriteVertex) } },
        .attributes = {
            { 0, 0, rhi::VertexFormat::Float32x3, offsetof(SpriteVertex, position) },
            { 1, 0, rhi::VertexFormat::Float32x4, offsetof(SpriteVertex, color) },
            { 2, 0, rhi::VertexFormat::Float32x3, offsetof(SpriteVertex, uv_tex) },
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

    // Pre-build a shared static index buffer for up to kMaxSpritesPerBatch quads (4 verts -> 6 indices).
    static_assert(kMaxSpritesPerBatch * 4u <= 65535u, "Batch vertex count must fit in uint16_t indices");
    std::vector<std::uint16_t> indices(static_cast<std::size_t>(kMaxSpritesPerBatch) * 6u);
    for (std::uint32_t i = 0; i < kMaxSpritesPerBatch; ++i) {
        const auto base_v = static_cast<std::uint16_t>(i * 4u);
        const std::size_t base_i = static_cast<std::size_t>(i) * 6u;
        indices[base_i + 0u] = static_cast<std::uint16_t>(base_v + 0u);
        indices[base_i + 1u] = static_cast<std::uint16_t>(base_v + 1u);
        indices[base_i + 2u] = static_cast<std::uint16_t>(base_v + 2u);
        indices[base_i + 3u] = static_cast<std::uint16_t>(base_v + 2u);
        indices[base_i + 4u] = static_cast<std::uint16_t>(base_v + 3u);
        indices[base_i + 5u] = static_cast<std::uint16_t>(base_v + 0u);
    }
    const auto index_bytes = std::as_bytes(std::span{ indices });
    quad_indices_ = device.create_buffer({ .size_bytes = index_bytes.size(), .usage = rhi::BufferUsage::Index });
    device.upload_buffer(*quad_indices_, index_bytes);

    const std::uint8_t white[4]{ 255, 255, 255, 255 };
    white_texture_ = Texture::create_rgba8_2d(device, 1, 1, white);
}

void SpritePass::add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                              const std::shared_ptr<const ResolvedScene>& scene) {
    if (scene->sprites.empty()) return;

    // Cull once and cache visible indices (preserving sorting_order).
    visible_indices_.clear();
    if (visible_indices_.capacity() < scene->sprites.size()) {
        visible_indices_.reserve(scene->sprites.size());
    }
    std::uint32_t culled_sprites = 0;
    for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(scene->sprites.size()); ++i) {
        if (scene->camera_frustum.intersects(scene->sprites[i].world_bounds)) {
            visible_indices_.push_back(i);
        } else {
            ++culled_sprites;
        }
    }
    if (scene->stats) {
        scene->stats->sprites_culled += culled_sprites;
    }
    if (visible_indices_.empty()) return;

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
            const std::size_t visible_count = visible_indices_.size();
            if (visible_count == 0) return;

            if (scene->stats) {
                scene->stats->sprites_drawn += static_cast<std::uint32_t>(visible_count);
            }

            const std::size_t total_bytes = visible_count * 4u * sizeof(SpriteVertex);
            buffer_slot_ = (buffer_slot_ + 1u) % kBufferSlots;
            auto& vb = vertex_buffers_[buffer_slot_];
            if (!vb || vb->desc().size_bytes < total_bytes) {
                if (vb) ctx.defer_release(std::move(vb));
                const std::size_t alloc_bytes = std::max<std::size_t>(
                    total_bytes, static_cast<std::size_t>(kInitialSpriteCap) * 4u * sizeof(SpriteVertex));
                vb = ctx.device().create_buffer({
                    .size_bytes = alloc_bytes,
                    .usage      = rhi::BufferUsage::Vertex,
                    .memory     = rhi::BufferMemory::HostVisible,
                });
            }

            auto& cmd = ctx.commands();
            cmd.bind_pipeline(get_or_create_pipeline(ctx.device(), res.attachment_formats()));
            cmd.bind_vertex_buffer(0, vb, 0);
            cmd.bind_index_buffer(quad_indices_, rhi::IndexType::Uint16, 0);

            const auto& render_data = scene->data;
            ctx.push_uniform(kCameraBinding, CameraUBO{
                scene->jittered_view_proj,
                glm::vec4(render_data.camera_.position_, 1.0f),
            });

            auto* dst = reinterpret_cast<SpriteVertex*>(vb->mapped().data());
            std::array<const Texture*, kMaxTextureSlots> batch_textures{};
            std::array<const Texture*, kMaxTextureSlots> bound_textures{};
            std::uint32_t batch_tex_count  = 0;
            std::uint32_t batch_start      = 0;
            std::uint32_t batch_sprites    = 0;
            bool          primed_all_slots = false;

            auto flush = [&]() {
                if (batch_sprites == 0) return;
                for (std::uint32_t slot = 0; slot < batch_tex_count; ++slot) {
                    const Texture* tex = batch_textures[slot];
                    if (bound_textures[slot] != tex) {
                        cmd.bind_sampled_image(slot, tex->view(), tex->sampler());
                        bound_textures[slot] = tex;
                    }
                }
                if (!primed_all_slots) {
                    for (std::uint32_t slot = batch_tex_count; slot < kMaxTextureSlots; ++slot) {
                        cmd.bind_sampled_image(slot, white_texture_->view(), white_texture_->sampler());
                        bound_textures[slot] = white_texture_.get();
                    }
                    primed_all_slots = true;
                }
                cmd.draw_indexed(batch_sprites * 6u, 0u, static_cast<std::int32_t>(batch_start * 4u));
                batch_start     += batch_sprites;
                batch_sprites    = 0;
                batch_tex_count  = 0;
            };

            for (const std::uint32_t idx : visible_indices_) {
                const auto& s = scene->sprites[idx];
                const Texture* tex = s.texture != nullptr ? s.texture : white_texture_.get();

                std::uint32_t tex_slot = kMaxTextureSlots;
                for (std::uint32_t slot = 0; slot < batch_tex_count; ++slot) {
                    if (batch_textures[slot] == tex) {
                        tex_slot = slot;
                        break;
                    }
                }

                if (batch_sprites >= kMaxSpritesPerBatch ||
                    (tex_slot == kMaxTextureSlots && batch_tex_count >= kMaxTextureSlots)) {
                    flush();
                    tex_slot = kMaxTextureSlots;
                }

                if (tex_slot == kMaxTextureSlots) {
                    tex_slot = batch_tex_count++;
                    batch_textures[tex_slot] = tex;
                }

                // Pre-compute world-space quad corners (avoiding mat4 translate multiply).
                const float x0 = -s.pivot.x;
                const float x1 = 1.0f - s.pivot.x;
                const float y0 = -s.pivot.y;
                const float y1 = 1.0f - s.pivot.y;
                const glm::vec3 right = glm::vec3(s.world_transform[0]);
                const glm::vec3 up    = glm::vec3(s.world_transform[1]);
                const glm::vec3 origin = glm::vec3(s.world_transform[3]);

                const glm::vec3 p0 = origin + right * x0 + up * y0;
                const glm::vec3 p1 = origin + right * x1 + up * y0;
                const glm::vec3 p2 = origin + right * x1 + up * y1;
                const glm::vec3 p3 = origin + right * x0 + up * y1;

                const float u0 = s.flip.x > 0.5f ? s.uv_rect.z : s.uv_rect.x;
                const float u1 = s.flip.x > 0.5f ? s.uv_rect.x : s.uv_rect.z;
                const float v0 = s.flip.y > 0.5f ? s.uv_rect.w : s.uv_rect.y;
                const float v1 = s.flip.y > 0.5f ? s.uv_rect.y : s.uv_rect.w;
                const float slot_f = static_cast<float>(tex_slot);

                // Convert sRGB tint to linear once per sprite instead of per fragment.
                const glm::vec4 linear_color{
                    std::pow(std::max(s.color.r, 0.0f), 2.2f),
                    std::pow(std::max(s.color.g, 0.0f), 2.2f),
                    std::pow(std::max(s.color.b, 0.0f), 2.2f),
                    s.color.a,
                };

                dst[0] = { p0, linear_color, { u0, v0, slot_f } };
                dst[1] = { p1, linear_color, { u1, v0, slot_f } };
                dst[2] = { p2, linear_color, { u1, v1, slot_f } };
                dst[3] = { p3, linear_color, { u0, v1, slot_f } };
                dst += 4;
                ++batch_sprites;
            }

            flush();
        });
}

} // namespace vulchovy::render
