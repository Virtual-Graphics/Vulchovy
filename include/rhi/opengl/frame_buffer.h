#pragma once
#include "object.h"
#include "rhi/image_view.h"
#include <cstdint>
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <vector>

namespace vulchovy::rhi::gl {

class FrameBuffer : public Object {
public:
    FrameBuffer();
    void set_draw_buffers(const std::vector<std::uint32_t>& indices);
    void set_draw_buffers_none();

    GLenum status() const;
    static const char* status_name(GLenum status);
    
    bool complete() const;

    void bind() const;
    static void unbind();

    void attach_color(const rhi::ImageView& view, std::uint32_t index = 0);
    void attach_depth(const rhi::ImageView& view);
    void attach_depth_stencil(const rhi::ImageView& view);
    void set_rendering_attachments(const rhi::ImageView* color, const rhi::ImageView* depth);

    void clear_color(const glm::vec4& color, std::uint32_t index = 0) const;
    void clear_depth(float depth = 1.0f) const;
    void clear_stencil(std::int32_t stencil = 0) const;

private:
    static void require_attachment(const rhi::ImageView& view, ImageViewUsage kind, ImageAspect aspect);
};

} // namespace vulchovy::rhi::gl
