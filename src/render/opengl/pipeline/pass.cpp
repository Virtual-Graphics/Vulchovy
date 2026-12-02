#include "render/opengl/pipeline/pass.h"

#include "rhi/log.h"
#include "rhi/opengl/command.h"
#include "rhi/opengl/shader.h"

namespace vulchovy::render {

Pass::Pass(const rhi::gl::PipelineState::Spec& pipeline_spec) : pipeline_state_(pipeline_spec) {}

void Pass::load_shaders(const char* vertex_source, const char* fragment_source) {
    ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Debug, "Compiling embedded shaders for pass '{}'", name());
    rhi::gl::Shader vertex_shader(rhi::gl::Shader::Type::Vertex, vertex_source);
    rhi::gl::Shader fragment_shader(rhi::gl::Shader::Type::Fragment, fragment_source);
    program_.attach(vertex_shader);
    program_.attach(fragment_shader);
    program_.link();
}

void Pass::bind_pipeline() {
    rhi::gl::PipelineState::reset_cache();
    rhi::gl::Command::apply(pipeline_state_);
    program_.use();
}

} // namespace vulchovy::render
