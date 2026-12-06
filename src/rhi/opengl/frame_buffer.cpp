#include "rhi/opengl/frame_buffer.h"

#include "rhi/opengl/image_view.h"

#include <algorithm>
#include <array>
#include <glm/gtc/type_ptr.hpp>
#include <stdexcept>

namespace vulchovy::rhi::gl {

FrameBuffer::FrameBuffer() : Object([](GLuint id) { glDeleteFramebuffers(1, &id); }) {
    glCreateFramebuffers(1, &id_);
}

void FrameBuffer::set_draw_buffers(const std::vector<std::uint32_t>& indices) {
    std::vector<GLenum> attachments;
    attachments.reserve(indices.size());
    for (std::uint32_t index: indices) {
        attachments.push_back(GL_COLOR_ATTACHMENT0 + index);
    }
    glNamedFramebufferDrawBuffers(id_, static_cast<GLsizei>(attachments.size()), attachments.data());
}

void FrameBuffer::set_draw_buffers_none() {
    glNamedFramebufferDrawBuffer(id_, GL_NONE);
    glNamedFramebufferReadBuffer(id_, GL_NONE);
}

void FrameBuffer::bind() const { glBindFramebuffer(GL_FRAMEBUFFER, id_); }
void FrameBuffer::unbind() { glBindFramebuffer(GL_FRAMEBUFFER, 0); }




void FrameBuffer::attach_color(const rhi::ImageView& view, std::uint32_t index) {
    require_attachment(view, ImageViewUsage::ColorAttachment, ImageAspect::Color);
    glNamedFramebufferTexture(id_, GL_COLOR_ATTACHMENT0 + index, require_opengl_image_view(view).native_texture(), 0);
}

void FrameBuffer::attach_depth(const rhi::ImageView& view) {
    require_attachment(view, ImageViewUsage::DepthStencilAttachment, ImageAspect::Depth);
    glNamedFramebufferTexture(id_, GL_DEPTH_ATTACHMENT, require_opengl_image_view(view).native_texture(), 0);
}

void FrameBuffer::attach_depth_stencil(const rhi::ImageView& view) {
    require_attachment(view, ImageViewUsage::DepthStencilAttachment, ImageAspect::DepthStencil);
    glNamedFramebufferTexture(id_, GL_DEPTH_STENCIL_ATTACHMENT, require_opengl_image_view(view).native_texture(), 0);
}

void FrameBuffer::set_rendering_attachments(std::span<const rhi::ImageView* const> colors, const rhi::ImageView* depth) {
    if (colors.size() > kMaxColorAttachments) {
        throw std::invalid_argument("Color attachment count exceeds kMaxColorAttachments");
    }

    std::array<GLenum, kMaxColorAttachments> draw_buffers{};
    std::uint32_t active_draw_buffers = 0;
    const auto slots_to_update = std::max<std::uint32_t>(attached_color_slots_, static_cast<std::uint32_t>(colors.size()));
    for (std::uint32_t i = 0; i < slots_to_update; ++i) {
        const rhi::ImageView* view = i < colors.size() ? colors[i] : nullptr;
        if (view) {
            attach_color(*view, i);
            draw_buffers[i] = GL_COLOR_ATTACHMENT0 + i;
            active_draw_buffers = i + 1;
        } else {
            glNamedFramebufferTexture(id_, GL_COLOR_ATTACHMENT0 + i, 0, 0);
            draw_buffers[i] = GL_NONE;
        }
    }
    attached_color_slots_ = active_draw_buffers;

    if (active_draw_buffers == 0) {
        glNamedFramebufferDrawBuffer(id_, GL_NONE);
        glNamedFramebufferReadBuffer(id_, GL_NONE);
    } else {
        glNamedFramebufferDrawBuffers(id_, static_cast<GLsizei>(active_draw_buffers), draw_buffers.data());
        glNamedFramebufferReadBuffer(id_, draw_buffers[0]);
    }

    // Clear the stencil binding as well when replacing a packed attachment.
    glNamedFramebufferTexture(id_, GL_DEPTH_STENCIL_ATTACHMENT, 0, 0);
    if (depth && depth->desc().aspect == ImageAspect::DepthStencil) {
        attach_depth_stencil(*depth);
    } else if (depth) {
        attach_depth(*depth);
    }
}

void FrameBuffer::clear_color(const glm::vec4& color, std::uint32_t index) const {
    glClearNamedFramebufferfv(id_, GL_COLOR, static_cast<GLint>(index), glm::value_ptr(color));
}

void FrameBuffer::clear_depth(float depth) const {
    glClearNamedFramebufferfv(id_, GL_DEPTH, 0, &depth);
}

void FrameBuffer::clear_stencil(std::int32_t stencil) const {
    glClearNamedFramebufferiv(id_, GL_STENCIL, 0, &stencil);
}




void FrameBuffer::require_attachment(const rhi::ImageView& view, ImageViewUsage kind, ImageAspect aspect) {
    if (view.desc().kind != kind || view.desc().aspect != aspect) {
        throw std::invalid_argument("Framebuffer attachment view has an incompatible kind or aspect");
    }
}

GLenum FrameBuffer::status() const { return glCheckNamedFramebufferStatus(id_, GL_FRAMEBUFFER); }

bool FrameBuffer::complete() const { return status() == GL_FRAMEBUFFER_COMPLETE; }

const char* FrameBuffer::status_name(GLenum status) {
    switch (status) {
        case GL_FRAMEBUFFER_COMPLETE:
            return "complete";
        case GL_FRAMEBUFFER_UNDEFINED:
            return "undefined";
        case GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT:
            return "incomplete attachment";
        case GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT:
            return "missing attachment";
        case GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER:
            return "incomplete draw buffer";
        case GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER:
            return "incomplete read buffer";
        case GL_FRAMEBUFFER_UNSUPPORTED:
            return "unsupported";
        case GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE:
            return "incomplete multisample";
        case GL_FRAMEBUFFER_INCOMPLETE_LAYER_TARGETS:
            return "incomplete layer targets";
        default:
            return "unknown";
    }
}

} // namespace vulchovy::rhi::gl
