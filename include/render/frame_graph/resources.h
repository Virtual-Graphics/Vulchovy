#pragma once

#include "render/frame_graph/types.h"
#include "rhi/buffer.h"
#include "rhi/image.h"
#include "rhi/image_view.h"
#include "rhi/rendering_info.h"

#include <cstdint>
#include <memory>
#include <optional>

namespace vulchovy::render::fg {

class FrameGraph;

// Per-pass resource resolver passed to a pass's execute callback.
// Validates that accessed handles were declared during setup, resolves cached ImageViews,
// and exposes the pass's attachment format signature for PSO compatibility.
class Resources {
public:
    rhi::Image&                 image(ImageHandle handle) const;
    std::shared_ptr<rhi::Image> image_ptr(ImageHandle handle) const;

    // Returns a cached sampled ImageView (automatically picks ImageAspect::Depth for depth formats
    // and ImageViewType::D2Array when array_layer_count > 1).
    const rhi::ImageView& sampled_view(ImageHandle handle,
                                       std::optional<rhi::ImageSubresourceRange> range = std::nullopt) const;

    // Returns a cached ImageView for an explicit descriptor.
    const rhi::ImageView& image_view(ImageHandle handle, const rhi::ImageViewDesc& desc) const;

    rhi::Buffer&                 buffer(BufferHandle handle) const;
    std::shared_ptr<rhi::Buffer> buffer_ptr(BufferHandle handle) const;

    // Attachment format signature of the currently executing Graphics pass (empty for non-Graphics passes).
    const rhi::AttachmentFormats& attachment_formats() const noexcept;

private:
    friend class FrameGraph;
    Resources(const FrameGraph& graph, std::uint32_t pass_index) noexcept
        : graph_(graph), pass_index_(pass_index) {}

    const FrameGraph& graph_;
    std::uint32_t     pass_index_ = 0;
};

} // namespace vulchovy::render::fg
