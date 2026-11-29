#include "gfx/opengl/interop.h"

#include "gfx/opengl/command.h"
#include "gfx/opengl/gl_render_target.h"

namespace vulchovy::gfx::opengl {

std::uint32_t color_texture_name(const RenderTarget& target) {
    const auto* color = require_opengl_target(target).color();
    return color ? color->image().id() : 0;
}

void bind_render_target(const RenderTarget& target) {
    require_opengl_target(target).bind();
}

void bind_default_framebuffer(std::uint32_t width, std::uint32_t height) {
    OpenGLRenderTarget::unbind();
    Command::set_viewport(width, height);
}

void clear_default_framebuffer(const glm::vec4& color) {
    OpenGLRenderTarget::unbind();
    Command::clear(color);
}

void invalidate_pipeline_state() { PipelineState::reset_cache(); }

} // namespace vulchovy::gfx::opengl
