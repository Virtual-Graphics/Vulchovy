#include "rhi/opengl/render_target.h"

#include "rhi/device.h"
#include "rhi/log.h"
#include <stdexcept>
#include <utility>

namespace vulchovy::rhi::gl {

namespace {

bool is_depth_format(ImageFormat format) {
    return format == ImageFormat::D24UNormS8UInt || format == ImageFormat::D32Float;
}

} // namespace

RenderTarget::RenderTarget(Device& device, const Spec& spec) : owner_(&device) {
    create(spec);
}

void RenderTarget::resize(std::uint32_t width, std::uint32_t height) {
    if (width == 0 || height == 0 || (width == spec_.width && height == spec_.height)) {
        return;
    }
    Spec resized = spec_;
    resized.width = width;
    resized.height = height;
    create(std::move(resized));
}

void RenderTarget::create(Spec spec) {
    if (spec.width == 0 || spec.height == 0) {
        throw std::invalid_argument("RenderTarget size must be non-zero");
    }
    if (spec.color_format && is_depth_format(*spec.color_format)) {
        throw std::invalid_argument("RenderTarget color format is a depth format");
    }
    if (spec.depth_format && !is_depth_format(*spec.depth_format)) {
        throw std::invalid_argument("RenderTarget depth format is not a depth format");
    }
    if (!spec.color_format && !spec.depth_format) {
        throw std::invalid_argument("RenderTarget needs at least one attachment");
    }

    FrameBuffer frame_buffer;
    std::shared_ptr<rhi::ImageView> color;
    std::shared_ptr<rhi::ImageView> depth;
    std::shared_ptr<rhi::ImageView> color_attachment;
    std::shared_ptr<rhi::ImageView> depth_attachment;

    const auto make_views = [&](ImageFormat format, ImageViewKind attachment_kind, ImageAspect attachment_aspect,
                                std::shared_ptr<rhi::ImageView>& attachment) {
        const ImageUsage attachment_usage = attachment_kind == ImageViewKind::ColorAttachment
                                                ? ImageUsage::ColorAttachment
                                                : ImageUsage::DepthStencilAttachment;
        auto image = owner_->create_image({ .format = format,
                                            .extent = { spec.width, spec.height, 1 },
                                            .usage = ImageUsage::Sampled | attachment_usage,
                                            .debug_name = spec.debug_name });
        ImageViewDesc view_desc{ .kind = attachment_kind, .format = format, .aspect = attachment_aspect,
                                 .debug_name = spec.debug_name };
        attachment = owner_->create_image_view(image, view_desc);
        view_desc.kind = ImageViewKind::Sampled;
        view_desc.aspect = is_depth_format(format) ? ImageAspect::Depth : ImageAspect::Color;
        return owner_->create_image_view(std::move(image), view_desc);
    };

    if (spec.color_format) {
        color = make_views(*spec.color_format, ImageViewKind::ColorAttachment, ImageAspect::Color, color_attachment);
        frame_buffer.attach_color(*color_attachment);
        frame_buffer.set_draw_buffers({ 0 });
    } else {
        frame_buffer.set_draw_buffers_none();
    }

    if (spec.depth_format) {
        const bool stencil = *spec.depth_format == ImageFormat::D24UNormS8UInt;
        depth = make_views(*spec.depth_format, ImageViewKind::DepthStencilAttachment,
                             stencil ? ImageAspect::DepthStencil : ImageAspect::Depth,
                             depth_attachment);
        if (stencil) {
            frame_buffer.attach_depth_stencil(*depth_attachment);
        } else {
            frame_buffer.attach_depth(*depth_attachment);
        }
    }

    if (!frame_buffer.complete()) {
        const GLenum status = frame_buffer.status();
        rhi::log::error("RenderTarget incomplete: {} ({}x{})", FrameBuffer::status_name(status), spec.width, spec.height);
        throw std::runtime_error("RenderTarget framebuffer incomplete");
    }

    // Keep the previous storage, views, framebuffer, and dimensions if creation fails.
    frame_buffer_ = std::move(frame_buffer);
    color_view_ = std::move(color);
    depth_view_ = std::move(depth);
    color_attachment_ = std::move(color_attachment);
    depth_attachment_ = std::move(depth_attachment);
    spec_ = std::move(spec);

    if (!created_before_) {
        rhi::log::info("RenderTarget created: {}x{} (color: {}, depth: {})", spec_.width, spec_.height,
                       spec_.color_format ? "on" : "off", spec_.depth_format ? "on" : "off");
        created_before_ = true;
    } else {
        rhi::log::debug("RenderTarget resized: {}x{}", spec_.width, spec_.height);
    }
}

void RenderTarget::bind() const {
    frame_buffer_.bind();
    glViewport(0, 0, static_cast<GLsizei>(spec_.width), static_cast<GLsizei>(spec_.height));
}

void RenderTarget::unbind() { FrameBuffer::unbind(); }

void RenderTarget::clear(const glm::vec4& color, float depth) const {
    clear_color(color);
    clear_depth(depth);
}

void RenderTarget::clear_color(const glm::vec4& color) const {
    if (color_attachment_) {
        frame_buffer_.clear_color(color);
    }
}

void RenderTarget::clear_depth(float depth) const {
    if (depth_attachment_) {
        frame_buffer_.clear_depth(depth);
    }
}

const RenderTarget& require_opengl_target(const rhi::RenderTarget& target) {
    const auto* opengl_target = dynamic_cast<const RenderTarget*>(&target);
    if (!opengl_target) throw std::invalid_argument("Render target does not use OpenGL");
    return *opengl_target;
}

} // namespace vulchovy::rhi::gl
