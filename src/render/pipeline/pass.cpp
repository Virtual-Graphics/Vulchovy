#include "render/pipeline/pass.h"

#include "rhi/log.h"
#include "rhi/opengl/shader.h"
#include "render/renderer.h"

namespace vulchovy::render {

Pass::Pass(const rhi::gl::PipelineState::Spec& pipeline_spec) : pipeline_state_(pipeline_spec) {}

void Pass::load_shaders(const char* vertex_source, const char* fragment_source) {
    rhi::log::debug("Compiling embedded shaders for pass '{}'", name());
    rhi::gl::Shader vertex_shader(rhi::gl::Shader::Type::Vertex, vertex_source);
    rhi::gl::Shader fragment_shader(rhi::gl::Shader::Type::Fragment, fragment_source);
    program_.attach(vertex_shader);
    program_.attach(fragment_shader);
    program_.link();
}

void Pass::begin_output(PassContext& ctx, rhi::ColorAttachmentOps color, rhi::DepthAttachmentOps depth) {
    if (!ctx.attachments_) {
        ctx.commands_.begin_default_rendering(static_cast<std::uint32_t>(ctx.viewport_.z),
                                              static_cast<std::uint32_t>(ctx.viewport_.w), color, depth, name());
        return;
    }
    const auto& target = *ctx.attachments_;
    rhi::RenderingInfo info{ .width = target.width, .height = target.height, .debug_name = name() };
    if (target.color) info.color = rhi::RenderingAttachment<rhi::ColorAttachmentOps>{ target.color, color };
    if (target.depth) info.depth = rhi::RenderingAttachment<rhi::DepthAttachmentOps>{ target.depth, depth };
    ctx.commands_.begin_rendering(std::move(info));
}

void Pass::bind_pipeline(PassContext& ctx) {
    ctx.commands_.bind_pipeline(pipeline_state_, program_);
}

} // namespace vulchovy::render
