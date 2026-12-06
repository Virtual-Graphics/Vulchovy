#pragma once

#include "render/frame_graph/types.h"
#include "rhi/rendering_info.h"

#include <cstdint>
#include <string_view>

namespace vulchovy::render::fg {

class FrameGraph;

// Setup builder for Compute, Transfer, and Custom passes (and base for GraphicsBuilder).
class Builder {
public:
    ImageHandle  create_image(std::string_view name, const ImageDesc& desc);
    BufferHandle create_buffer(std::string_view name, const BufferDesc& desc);

    ImageHandle read(ImageHandle image, rhi::ResourceUsage usage,
                     rhi::ImageSubresourceRange range = kAllSubresources);
    ImageHandle write(ImageHandle image, rhi::ResourceUsage usage,
                      rhi::ImageSubresourceRange range = kAllSubresources);

    BufferHandle read(BufferHandle buffer, rhi::ResourceUsage usage);
    BufferHandle write(BufferHandle buffer, rhi::ResourceUsage usage);

    void set_side_effect(bool value = true);

protected:
    friend class FrameGraph;
    Builder(FrameGraph& graph, std::uint32_t pass_index) noexcept
        : graph_(graph), pass_index_(pass_index) {}

    FrameGraph&   graph_;
    std::uint32_t pass_index_ = 0;
};

// Setup builder for Graphics passes with declarative color/depth attachments.
// FrameGraph automatically emits barriers before begin_rendering() and calls end_rendering().
class GraphicsBuilder : public Builder {
public:
    // Declares a color attachment at slot [0, kMaxColorAttachments).
    // LoadOp::Load automatically implies ColorAttachmentReadWrite; Clear/DontCare implies ColorAttachmentWrite.
    ImageHandle write_color(std::uint32_t slot, ImageHandle image,
                            rhi::ColorAttachmentOps ops = {},
                            rhi::ImageSubresourceRange range = kFirstSubresource);

    // Declares a writable depth/stencil attachment.
    ImageHandle write_depth(ImageHandle image,
                            rhi::DepthAttachmentOps ops = {},
                            rhi::ImageSubresourceRange range = kFirstSubresource);

    // Declares a read-only depth/stencil attachment (LoadOp::Load, StoreOp::DontCare, DepthStencilReadOnly).
    // Compatible with calling read(image, FragmentShaderRead) in the same pass.
    ImageHandle read_depth(ImageHandle image,
                           rhi::ImageSubresourceRange range = kFirstSubresource);

private:
    friend class FrameGraph;
    using Builder::Builder;
};

} // namespace vulchovy::render::fg
