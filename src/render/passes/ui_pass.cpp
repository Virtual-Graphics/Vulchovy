#include "render/passes/ui_pass.h"

#include "render/render_blackboard.h"
#include "render/resources/texture.h"
#include "render/shaders/embedded_shaders.h"
#include "rhi/device.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <glm/gtc/matrix_transform.hpp>
#include <span>
#include <vector>

namespace vulchovy::render {
namespace {

struct alignas(16) UIUBO {
    glm::mat4 proj;
};

struct UIVertex {
    glm::vec2 position; // screen-space pixel coordinates (top-left origin)
    glm::vec4 color;    // display-space RGBA color
    glm::vec3 uv_tex;   // xy = UV, z = texture slot [0..kMaxTextureSlots - 1]
    glm::vec2 mode_px;  // x = shader mode (0 = Image, 1 = MSDF), y = px_range
};

constexpr std::uint32_t kUIBinding        = 0;
constexpr std::uint32_t kInitialQuadCap   = 256;

} // namespace

UIPass::UIPass(rhi::Device& device) {
    pipeline_desc_.vertex_layout = {
        .bindings   = { { 0, sizeof(UIVertex) } },
        .attributes = {
            { 0, 0, rhi::VertexFormat::Float32x2, offsetof(UIVertex, position) },
            { 1, 0, rhi::VertexFormat::Float32x4, offsetof(UIVertex, color) },
            { 2, 0, rhi::VertexFormat::Float32x3, offsetof(UIVertex, uv_tex) },
            { 3, 0, rhi::VertexFormat::Float32x2, offsetof(UIVertex, mode_px) },
        },
    };
    pipeline_desc_.cull_mode = rhi::CullMode::None;
    pipeline_desc_.depth     = { .test = false, .write = false };
    pipeline_desc_.blend     = {
        .enabled   = true,
        .src_color = rhi::BlendFactor::SrcAlpha,
        .dst_color = rhi::BlendFactor::OneMinusSrcAlpha,
        .src_alpha = rhi::BlendFactor::One,
        .dst_alpha = rhi::BlendFactor::OneMinusSrcAlpha,
    };
    set_shaders(shaders::ui_vert, shaders::ui_frag);

    static_assert(kMaxQuadsPerBatch * 4u <= 65535u, "Batch vertex count must fit in uint16_t indices");
    std::vector<std::uint16_t> indices(static_cast<std::size_t>(kMaxQuadsPerBatch) * 6u);
    for (std::uint32_t i = 0; i < kMaxQuadsPerBatch; ++i) {
        const auto        base_v = static_cast<std::uint16_t>(i * 4u);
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

void UIPass::add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                          const std::shared_ptr<const ResolvedScene>& scene) {
    const auto& main = blackboard.get<MainTargetData>();
    if (!main.color || main.width == 0 || main.height == 0) return;
    add_to_graph(graph, scene, main.color, main.width, main.height);
}

void UIPass::add_to_graph(fg::FrameGraph& graph, const std::shared_ptr<const ResolvedScene>& scene,
                          fg::ImageHandle target_color, std::uint32_t width, std::uint32_t height) {
    if (!target_color || width == 0 || height == 0 || scene->ui_quads.empty()) return;

    struct PassData {};

    graph.add_graphics_pass<PassData>(name(),
        [&](fg::GraphicsBuilder& builder, PassData&) {
            builder.write_color(0, target_color, { .load = rhi::LoadOp::Load });
        },
        [this, scene, width, height](const PassData&, const fg::Resources& res, RenderContext& ctx) {
            const std::size_t quad_count = scene->ui_quads.size();
            if (quad_count == 0) return;

            if (scene->stats) {
                scene->stats->ui_quads_drawn += static_cast<std::uint32_t>(quad_count);
            }

            const std::size_t total_bytes = quad_count * 4u * sizeof(UIVertex);
            buffer_slot_ = (buffer_slot_ + 1u) % kBufferSlots;
            auto& vb = vertex_buffers_[buffer_slot_];
            if (!vb || vb->desc().size_bytes < total_bytes) {
                if (vb) ctx.defer_release(std::move(vb));
                const std::size_t alloc_bytes = std::max<std::size_t>(
                    total_bytes, static_cast<std::size_t>(kInitialQuadCap) * 4u * sizeof(UIVertex));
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

            const glm::mat4 proj = glm::ortho(0.0f, static_cast<float>(width),
                                              static_cast<float>(height), 0.0f, -1.0f, 1.0f);
            ctx.push_uniform(kUIBinding, UIUBO{ proj });

            auto* dst = reinterpret_cast<UIVertex*>(vb->mapped().data());
            std::array<const Texture*, kMaxTextureSlots> batch_textures{};
            std::array<const Texture*, kMaxTextureSlots> bound_textures{};
            std::uint32_t batch_tex_count  = 0;
            std::uint32_t batch_start      = 0;
            std::uint32_t batch_quads      = 0;
            bool          primed_all_slots = false;

            auto flush = [&]() {
                if (batch_quads == 0) return;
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
                cmd.draw_indexed(batch_quads * 6u, 0u, static_cast<std::int32_t>(batch_start * 4u));
                batch_start     += batch_quads;
                batch_quads      = 0;
                batch_tex_count  = 0;
            };

            for (const auto& q : scene->ui_quads) {
                const Texture* tex = q.texture != nullptr ? q.texture : white_texture_.get();

                std::uint32_t tex_slot = kMaxTextureSlots;
                for (std::uint32_t slot = 0; slot < batch_tex_count; ++slot) {
                    if (batch_textures[slot] == tex) {
                        tex_slot = slot;
                        break;
                    }
                }

                if (batch_quads >= kMaxQuadsPerBatch ||
                    (tex_slot == kMaxTextureSlots && batch_tex_count >= kMaxTextureSlots)) {
                    flush();
                    tex_slot = kMaxTextureSlots;
                }

                if (tex_slot == kMaxTextureSlots) {
                    tex_slot = batch_tex_count++;
                    batch_textures[tex_slot] = tex;
                }

                const float x0 = q.rect.x;
                const float y0 = q.rect.y;
                const float x1 = q.rect.x + q.rect.z;
                const float y1 = q.rect.y + q.rect.w;

                const float u0 = q.uv_rect.x;
                const float v0 = q.uv_rect.y;
                const float u1 = q.uv_rect.z;
                const float v1 = q.uv_rect.w;

                const float     slot_f = static_cast<float>(tex_slot);
                const glm::vec2 mode_px{ static_cast<float>(q.shader_mode), q.px_range };

                dst[0] = { { x0, y0 }, q.color, { u0, v0, slot_f }, mode_px };
                dst[1] = { { x1, y0 }, q.color, { u1, v0, slot_f }, mode_px };
                dst[2] = { { x1, y1 }, q.color, { u1, v1, slot_f }, mode_px };
                dst[3] = { { x0, y1 }, q.color, { u0, v1, slot_f }, mode_px };
                dst += 4;
                ++batch_quads;
            }

            flush();
        });
}

} // namespace vulchovy::render
