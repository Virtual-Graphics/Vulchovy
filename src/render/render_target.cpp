#include "render/render_target.h"

#include "rhi/device.h"

#include <stdexcept>
#include <utility>

namespace vulchovy::render {

RenderTarget::RenderTarget(rhi::Device& device, const Spec& spec)
        : device_(device), 
          color_format_(spec.color_format), 
          depth_format_(spec.depth_format),
          sample_color_(spec.sample_color), 
          sample_depth_(spec.sample_depth), 
          debug_name_(spec.debug_name) 
{
    if (!color_format_ && !depth_format_) throw std::invalid_argument("Render target requires an attachment");
    if (sample_color_ && !color_format_) throw std::invalid_argument("Sampling color requires a color attachment");
    if (sample_depth_ && !depth_format_) throw std::invalid_argument("Sampling depth requires a depth attachment");
    resize(spec.width, spec.height);
}

void RenderTarget::resize(std::uint32_t width, std::uint32_t height) {
    using namespace rhi;
    const auto& limits = device_.limits();
    if (width == 0 || height == 0 || width > limits.max_render_target_width || height > limits.max_render_target_height) {
        throw std::invalid_argument("Render target extent exceeds device limits");
    }
    if (width == attachments_.width && height == attachments_.height) { 
        return;
    }

    const Extent3D extent{ width, height, 1 };
    RenderAttachments attachments{ .width = width, .height = height };
    std::shared_ptr<ImageView> sampled_color;
    std::shared_ptr<ImageView> sampled_depth;
    if (color_format_) {
        auto usage = ImageUsage::ColorAttachment;
        if (sample_color_) {
            usage = usage | ImageUsage::Sampled;
        }

        auto color = device_.create_image({ .format = *color_format_, .extent = extent, .usage = usage, .debug_name = debug_name_ });
        attachments.color = device_.create_default_image_view(color, ImageViewUsage::ColorAttachment);
        if (sample_color_) {
            sampled_color = device_.create_default_image_view(std::move(color), ImageViewUsage::Sampled);
        }
    }

    if (depth_format_) {
        auto usage = ImageUsage::DepthStencilAttachment;
        if (sample_depth_) {
            usage = usage | ImageUsage::Sampled;
        }

        auto depth = device_.create_image({ .format = *depth_format_, .extent = extent, .usage = usage, .debug_name = debug_name_ });
        attachments.depth = device_.create_default_image_view(depth, ImageViewUsage::DepthStencilAttachment);
        if (sample_depth_) {
            sampled_depth = device_.create_default_image_view(std::move(depth), ImageViewUsage::Sampled);
        }
    }
    attachments_   = std::move(attachments);
    sampled_color_ = std::move(sampled_color);
    sampled_depth_ = std::move(sampled_depth);
}

} // namespace vulchovy::render
