#pragma once
#include "frame_buffer.h"
#include "rhi/render_target.h"
#include <cstdint>
#include <memory>
#include <optional>

namespace vulchovy::rhi::gl {

class RenderTarget final : public rhi::RenderTarget {
public:
    RenderTarget(Device& device, const Spec& spec);

    void resize(std::uint32_t width, std::uint32_t height) override;

    void bind() const override;
    static void unbind();

    void clear(const glm::vec4& color, float depth = 1.0f) const override;
    void clear_color(const glm::vec4& color) const;
    void clear_depth(float depth = 1.0f) const;

    const FrameBuffer& frame_buffer() const { return frame_buffer_; }

    std::uint32_t width() const override { return spec_.width; }
    std::uint32_t height() const override { return spec_.height; }
    const Device& device() const noexcept override { return *owner_; }
    std::shared_ptr<rhi::ImageView> color_view() const override { return color_view_; }
    std::shared_ptr<rhi::ImageView> depth_view() const override { return depth_view_; }
    std::shared_ptr<rhi::ImageView> color_attachment() const override { return color_attachment_; }
    std::shared_ptr<rhi::ImageView> depth_attachment() const override { return depth_attachment_; }

private:
    void create(Spec spec);

    Spec spec_;
    Device* owner_;
    std::shared_ptr<rhi::ImageView> color_view_;
    std::shared_ptr<rhi::ImageView> depth_view_;
    std::shared_ptr<rhi::ImageView> color_attachment_;
    std::shared_ptr<rhi::ImageView> depth_attachment_;
    FrameBuffer frame_buffer_;
    bool created_before_ = false;
};

const RenderTarget& require_opengl_target(const rhi::RenderTarget& target);

} // namespace vulchovy::rhi::gl
