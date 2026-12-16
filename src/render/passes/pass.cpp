#include "render/passes/pass.h"

#include "render/resources/mesh_gpu.h"
#include "rhi/log.h"

namespace vulchovy::render {

void Pass::set_shaders(const char* vertex_source, const char* fragment_source) {
    pipeline_desc_.vertex_shader   = { vertex_source };
    pipeline_desc_.fragment_shader = { fragment_source };
    pipeline_desc_.debug_name      = name();
}

rhi::GraphicsPipeline& Pass::get_or_create_pipeline(rhi::Device& device, const rhi::AttachmentFormats& formats) {
    return get_or_create_pipeline(device, formats, pipeline_desc_.cull_mode);
}

rhi::GraphicsPipeline& Pass::get_or_create_pipeline(rhi::Device& device, const rhi::AttachmentFormats& formats,
                                                    rhi::CullMode cull_mode) {
    const PipelineKey key{ formats, cull_mode };
    for (const auto& [cached_key, pipeline] : pipeline_cache_) {
        if (cached_key == key) return *pipeline;
    }

    rhi::log::debug("Creating pipeline for pass '{}'", name());
    auto desc               = pipeline_desc_;
    desc.attachment_formats = formats;
    desc.cull_mode          = cull_mode;
    auto pipeline           = device.create_graphics_pipeline(desc);
    auto& ref               = *pipeline;
    pipeline_cache_.emplace_back(key, std::move(pipeline));
    return ref;
}

void Pass::draw_mesh(rhi::CommandBuffer& commands, const MeshGPU& mesh) {
    draw_mesh(commands, mesh, 0, mesh.index_count);
}

void Pass::draw_mesh(rhi::CommandBuffer& commands, const MeshGPU& mesh,
                     std::uint32_t index_offset, std::uint32_t index_count) {
    if (index_count == 0) return;
    commands.bind_vertex_buffer(0, mesh.vertices);
    commands.bind_index_buffer(mesh.indices, rhi::IndexType::Uint32);
    commands.draw_indexed(index_count, index_offset);
}

} // namespace vulchovy::render
