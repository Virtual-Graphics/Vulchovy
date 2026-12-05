#pragma once

#include "rhi/image_view.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace vulchovy::render {

struct RenderAttachments {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::shared_ptr<rhi::ImageView> color;
    std::shared_ptr<rhi::ImageView> depth;
};

// Owns offscreen attachment views. The device must outlive the target and its views.
class RenderTarget {
public:
    struct Spec {
        std::uint32_t width = 1;
        std::uint32_t height = 1;
        std::optional<rhi::ImageFormat> color_format = rhi::ImageFormat::RGBA8UNorm;
        std::optional<rhi::ImageFormat> depth_format = rhi::ImageFormat::D24UNormS8UInt;
        bool sample_color = false;
        bool sample_depth = false;
        std::string debug_name;
    };

    RenderTarget(rhi::Device& device, const Spec& spec);
    RenderTarget(const RenderTarget&) = delete;
    RenderTarget& operator=(const RenderTarget&) = delete;

    // Resize requires a nonzero extent. Retained views keep the previous images alive.
    void resize(std::uint32_t width, std::uint32_t height);
    const RenderAttachments& attachments() const noexcept { return attachments_; }
    // Available when Spec::sample_color is enabled.
    std::shared_ptr<rhi::ImageView> sampled_color_view() const noexcept { return sampled_color_; }
    // Available when Spec::sample_depth is enabled.
    std::shared_ptr<rhi::ImageView> sampled_depth_view() const noexcept { return sampled_depth_; }

private:
    rhi::Device& device_;
    std::optional<rhi::ImageFormat> color_format_;
    std::optional<rhi::ImageFormat> depth_format_;
    bool sample_color_;
    bool sample_depth_;
    std::string debug_name_;
    RenderAttachments attachments_;
    std::shared_ptr<rhi::ImageView> sampled_color_;
    std::shared_ptr<rhi::ImageView> sampled_depth_;
};

} // namespace vulchovy::render
