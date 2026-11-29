#include "render/opengl/pipeline/pass.h"

#include "rhi/log.h"
#include "rhi/opengl/command.h"
#include "rhi/opengl/shader.h"

namespace vulchovy::render {

Pass::Pass(const rhi::PipelineState::Spec& pipeline_spec) : pipeline_state_(pipeline_spec) {}

void Pass::load_shaders(const char* vertex_source, const char* fragment_source) {
    ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Debug, "Compiling embedded shaders for pass '{}'", name());
    rhi::Shader vertex_shader(rhi::Shader::Type::Vertex, vertex_source);
    rhi::Shader fragment_shader(rhi::Shader::Type::Fragment, fragment_source);
    program_.attach(vertex_shader);
    program_.attach(fragment_shader);
    program_.link();
}

void Pass::bind_pipeline() {
    rhi::PipelineState::reset_cache();
    rhi::Command::apply(pipeline_state_);
    program_.use();
}

} // namespace vulchovy::render
