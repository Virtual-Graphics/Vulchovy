#include "rhi/opengl/render_target.h"

#include "rhi/log.h"
#include <stdexcept>

namespace vulchovy::rhi::gl {

namespace {

bool is_depth_format(Image::Format format) {
    return format == Image::Format::Depth24Stencil8 || format == Image::Format::Depth32F;
}

} // namespace

OpenGLRenderTarget::OpenGLRenderTarget(const Spec& spec, const Device* owner, const LogSink* log)
        : spec_(spec), owner_(owner), log_(log) {
    if (spec_.width == 0 || spec_.height == 0) {
        throw std::invalid_argument("OpenGLRenderTarget size must be non-zero");
    }
    if (spec_.depth_format && !is_depth_format(*spec_.depth_format)) {
        throw std::invalid_argument("OpenGLRenderTarget depth format is not a depth format");
    }
    if (!spec_.color_format && !spec_.depth_format) {
        throw std::invalid_argument("OpenGLRenderTarget needs at least one attachment");
    }
    create();
}

void OpenGLRenderTarget::resize(std::uint32_t width, std::uint32_t height) {
    if (width == 0 || height == 0 || (width == spec_.width && height == spec_.height)) {
        return;
    }
    spec_.width = width;
    spec_.height = height;
    create();
}

void OpenGLRenderTarget::bind() const {
    frame_buffer_.bind();
    glViewport(0, 0, static_cast<GLsizei>(spec_.width), static_cast<GLsizei>(spec_.height));
}

void OpenGLRenderTarget::unbind() { FrameBuffer::unbind(); }

void OpenGLRenderTarget::clear(const glm::vec4& color, float depth) const {
    clear_color(color);
    clear_depth(depth);
}

void OpenGLRenderTarget::clear_color(const glm::vec4& color) const {
    if (color_) {
        frame_buffer_.clear_color(color);
    }
}

void OpenGLRenderTarget::clear_depth(float depth) const {
    if (depth_) {
        frame_buffer_.clear_depth(depth);
    }
}

void OpenGLRenderTarget::create() {
    detail::LogScope log_scope(log_);
    color_.reset();
    depth_.reset();

    if (spec_.color_format) {
        color_ = std::make_unique<Texture>(Image(*spec_.color_format, spec_.width, spec_.height),
                Sampler(spec_.sampler));
        frame_buffer_.attach_color(color_->image());
        frame_buffer_.set_draw_buffers({ 0 });
    } else {
        frame_buffer_.set_draw_buffers_none();
    }

    if (spec_.depth_format) {
        const Sampler::Spec depth_sampler = spec_.depth_sampler.value_or(spec_.sampler);
        depth_ = std::make_unique<Texture>(Image(*spec_.depth_format, spec_.width, spec_.height),
                Sampler(depth_sampler));
        if (*spec_.depth_format == Image::Format::Depth24Stencil8) {
            frame_buffer_.attach_depth_stencil(depth_->image());
        } else {
            frame_buffer_.attach_depth(depth_->image());
        }
    }

    if (!frame_buffer_.complete()) {
        const GLenum status = frame_buffer_.status();
        ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Error, "OpenGLRenderTarget incomplete: {} ({}x{})", FrameBuffer::status_name(status),
                spec_.width, spec_.height);
        throw std::runtime_error("OpenGLRenderTarget framebuffer incomplete");
    }

    if (!created_before_) {
        ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Info, "OpenGLRenderTarget created: {}x{} (color: {}, depth: {})", spec_.width, spec_.height,
                spec_.color_format ? "on" : "off", spec_.depth_format ? "on" : "off");
        created_before_ = true;
    } else {
        ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Debug, "OpenGLRenderTarget resized: {}x{}", spec_.width, spec_.height);
    }
}

const OpenGLRenderTarget& require_opengl_target(const RenderTarget& target) {
    const auto* opengl_target = dynamic_cast<const OpenGLRenderTarget*>(&target);
    if (!opengl_target) throw std::invalid_argument("Render target does not use OpenGL");
    return *opengl_target;
}

} // namespace vulchovy::rhi::gl
