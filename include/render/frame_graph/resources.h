#pragma once

#include "render/frame_graph/builder.h"
#include "rhi/buffer.h"
#include "rhi/image.h"
#include "rhi/image_view.h"
#include "rhi/rendering_info.h"

#include <cstdint>
#include <memory>
#include <optional>

namespace vulchovy::render::fg {

class FrameGraph;

// Execute-time resource accessor scoped to the currently running pass.
class Resources {
public:
    rhi::Image&                   image(ImageHandle handle) const;
    std::shared_ptr<rhi::Image>   image_ptr(ImageHandle handle) const;
    const rhi::ImageView&         sampled_view(ImageHandle handle,
                                               std::optional<rhi::ImageSubresourceRange> range = std::nullopt) const;
    const rhi::ImageView&         image_view(ImageHandle handle, const rhi::ImageViewDesc& desc) const;
    rhi::Buffer&                  buffer(BufferHandle handle) const;
    std::shared_ptr<rhi::Buffer>  buffer_ptr(BufferHandle handle) const;
    const rhi::AttachmentFormats& attachment_formats() const noexcept;

private:
    friend class FrameGraph;
    Resources(const FrameGraph& graph, std::uint32_t pass_index) noexcept
        : graph_(graph), pass_index_(pass_index) {}

    const FrameGraph& graph_;
    std::uint32_t     pass_index_ = 0;
};

} // namespace vulchovy::render::fg
