#include "render/passes/debug_pass.h"

#include "render/render_blackboard.h"
#include "render/shaders/embedded_shaders.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <glm/packing.hpp>
#include <vector>

namespace vulchovy::render {
namespace {

struct alignas(16) LineCameraUBO {
    glm::mat4 view_proj;
    glm::vec4 view_pos;
};

struct DebugVertex {
    glm::vec3     position;
    std::uint32_t color;
};

constexpr std::uint32_t kCameraBinding = 0;

} // namespace

DebugPass::LineStage::LineStage(bool depth_tested) : depth_tested_(depth_tested) {
    pipeline_desc_.vertex_layout = {
        .bindings   = { { 0, sizeof(DebugVertex) } },
        .attributes = {
            { 0, 0, rhi::VertexFormat::Float32x3, offsetof(DebugVertex, position) },
            { 1, 0, rhi::VertexFormat::UNorm8x4,  offsetof(DebugVertex, color) },
        },
    };
    pipeline_desc_.topology = rhi::PrimitiveTopology::Lines;
    pipeline_desc_.depth    = { .test = depth_tested, .write = false, .func = rhi::CompareOp::LessEqual };
    pipeline_desc_.blend    = {
        .enabled   = true,
        .src_color = rhi::BlendFactor::SrcAlpha,
        .dst_color = rhi::BlendFactor::OneMinusSrcAlpha,
        .src_alpha = rhi::BlendFactor::One,
        .dst_alpha = rhi::BlendFactor::OneMinusSrcAlpha,
    };
    set_shaders(shaders::debug_line_vert, shaders::debug_line_frag);
}

DebugPass::DebugPass(rhi::Device& device) {
    (void)device;
}

void DebugPass::add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                             const CameraData& camera, const DebugDrawData& debug_data) {
    if (debug_data.lines.empty()) return;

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
        [this, camera, debug_data](const PassData&, const fg::Resources& res, RenderContext& ctx) {
            auto& cmd = ctx.commands();
            const glm::mat4 view_proj = camera.projection_ * camera.view_;

            std::vector<DebugVertex> depth_verts;
            std::vector<DebugVertex> overlay_verts;
            depth_verts.reserve(debug_data.lines.size() * 2);
            for (const auto& line : debug_data.lines) {
                const std::uint32_t packed = glm::packUnorm4x8(glm::clamp(line.color, 0.0f, 1.0f));
                auto& dst = line.depth_tested ? depth_verts : overlay_verts;
                dst.push_back({ line.start, packed });
                dst.push_back({ line.end,   packed });
            }

            const std::size_t total_verts = depth_verts.size() + overlay_verts.size();
            const std::size_t total_bytes = total_verts * sizeof(DebugVertex);
            if (total_bytes == 0) return;

            buffer_slot_ = (buffer_slot_ + 1) % kBufferSlots;
            auto& vb = line_vbs_[buffer_slot_];
            if (!vb || vb->desc().size_bytes < total_bytes) {
                if (vb) ctx.defer_release(std::move(vb));
                vb = ctx.device().create_buffer({
                    .size_bytes = std::max<std::size_t>(total_bytes, 16u * 1024u),
                    .usage      = rhi::BufferUsage::Vertex,
                    .memory     = rhi::BufferMemory::HostVisible,
                });
            }

            std::byte* mapped = vb->mapped().data();
            if (!depth_verts.empty()) {
                std::memcpy(mapped, depth_verts.data(), depth_verts.size() * sizeof(DebugVertex));
            }
            const std::size_t overlay_offset_bytes = depth_verts.size() * sizeof(DebugVertex);
            if (!overlay_verts.empty()) {
                std::memcpy(mapped + overlay_offset_bytes, overlay_verts.data(),
                            overlay_verts.size() * sizeof(DebugVertex));
            }

            ctx.push_uniform(kCameraBinding, LineCameraUBO{
                view_proj,
                glm::vec4(camera.position_, 1.0f),
            });

            if (!depth_verts.empty()) {
                cmd.bind_pipeline(line_depth_stage_.pipeline(ctx.device(), res.attachment_formats()));
                cmd.bind_vertex_buffer(0, vb, 0);
                cmd.draw(static_cast<std::uint32_t>(depth_verts.size()));
            }
            if (!overlay_verts.empty()) {
                cmd.bind_pipeline(line_overlay_stage_.pipeline(ctx.device(), res.attachment_formats()));
                cmd.bind_vertex_buffer(0, vb, overlay_offset_bytes);
                cmd.draw(static_cast<std::uint32_t>(overlay_verts.size()));
            }
        });
}

} // namespace vulchovy::render
