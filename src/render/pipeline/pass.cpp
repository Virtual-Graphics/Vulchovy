#include "render/pipeline/pass.h"

#include "rhi/log.h"
#include "render/renderer.h"
#include "render/resources/mesh_gpu.h"

namespace vulchovy::render {

void Pass::load_shaders(rhi::Device& device, const char* vertex_source, const char* fragment_source) {
    rhi::log::debug("Creating pipeline for pass '{}'", name());
    pipeline_desc_.vertex_shader   = { vertex_source };
    pipeline_desc_.fragment_shader = { fragment_source };
    pipeline_desc_.debug_name      = name();
    pipeline_ = device.create_graphics_pipeline(pipeline_desc_);
}

void Pass::begin_output(PassContext& ctx, rhi::ColorAttachmentOps color, rhi::DepthAttachmentOps depth) {
    rhi::RenderingInfo info{
        .width       = ctx.output_width_,
        .height      = ctx.output_height_,
        .debug_name  = name(),
    };
    if (ctx.attachments_) {
        const auto& target = *ctx.attachments_;
        if (target.color) info.color = rhi::RenderingAttachment<rhi::ColorAttachmentOps>{ target.color, color };
        if (target.depth) info.depth = rhi::RenderingAttachment<rhi::DepthAttachmentOps>{ target.depth, depth };
    } else {
        info.window_output = true;
        info.color = rhi::RenderingAttachment<rhi::ColorAttachmentOps>{ nullptr, color };
        info.depth = rhi::RenderingAttachment<rhi::DepthAttachmentOps>{ nullptr, depth };
    }
    ctx.commands_.begin_rendering(std::move(info));
}

void Pass::bind_pipeline(PassContext& ctx) {
    ctx.commands_.bind_pipeline(*pipeline_);
}

void Pass::draw_mesh(rhi::CommandBuffer& commands, const MeshGPU& mesh) {
    if (mesh.index_count == 0) return;
    commands.bind_vertex_buffer(0, mesh.vertices);
    commands.bind_index_buffer(mesh.indices, rhi::IndexType::Uint32);
    commands.draw_indexed(mesh.index_count);
}

} // namespace vulchovy::render
