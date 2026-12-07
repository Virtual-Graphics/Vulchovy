#pragma once

#include "rhi/barrier.h"
#include "rhi/buffer.h"
#include "rhi/image.h"
#include "rhi/image_view.h"
#include "rhi/rendering_info.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace vulchovy::render::fg {

inline constexpr std::uint16_t kInvalidResourceIndex = 0xFFFFu;

using rhi::kAllSubresources;
using rhi::kFirstSubresource;
using rhi::kRemainingArrayLayers;
using rhi::kRemainingMipLevels;
using rhi::subresource_layer;
using rhi::subresource_mip;

struct ResourceHandle {
    std::uint16_t index      = kInvalidResourceIndex;
    std::uint16_t generation = 0;

    explicit constexpr operator bool() const noexcept { return index != kInvalidResourceIndex; }
    constexpr bool operator==(const ResourceHandle&) const = default;
};

struct ImageHandle  : ResourceHandle {};
struct BufferHandle : ResourceHandle {};

struct BackbufferHandles {
    ImageHandle color;
    ImageHandle depth;
};

// Transient image descriptor. rhi::ImageUsage is inferred automatically from live passes
// and OR'd with extra_usage.
struct ImageDesc {
    rhi::ImageDimension dimension       = rhi::ImageDimension::D2;
    rhi::ImageFormat    format          = rhi::ImageFormat::RGBA8UNorm;
    rhi::Extent3D       extent          = { 1, 1, 1 };
    std::uint32_t       mip_levels      = 1;
    std::uint32_t       array_layers    = 1;
    std::uint32_t       samples         = 1;
    bool                cube_compatible = false;
    rhi::ImageUsage     extra_usage     = rhi::ImageUsage::None;
};

// Transient buffer descriptor. rhi::BufferUsage is inferred automatically from live passes
// and OR'd with extra_usage.
struct BufferDesc {
    std::size_t       size_bytes  = 0;
    rhi::BufferMemory memory      = rhi::BufferMemory::DeviceLocal;
    rhi::BufferUsage  extra_usage = rhi::BufferUsage::None;
};

class FrameGraph;

// Setup builder for generic passes (Compute, Transfer/Readback, ImGui, custom).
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

    ImageHandle  declare_image_access(ImageHandle image, rhi::ResourceUsage usage,
                                      rhi::ImageSubresourceRange range, bool is_write);
    BufferHandle declare_buffer_access(BufferHandle buffer, rhi::ResourceUsage usage, bool is_write);

    FrameGraph&   graph_;
    std::uint32_t pass_index_ = 0;
};

// Setup builder for Graphics passes with declarative color/depth attachments.
class GraphicsBuilder : public Builder {
public:
    ImageHandle write_color(std::uint32_t slot, ImageHandle image,
                            rhi::ColorAttachmentOps ops = {},
                            rhi::ImageSubresourceRange range = kFirstSubresource);

    ImageHandle write_depth(ImageHandle image,
                            rhi::DepthAttachmentOps ops = {},
                            rhi::ImageSubresourceRange range = kFirstSubresource);

    ImageHandle read_depth(ImageHandle image,
                           rhi::ImageSubresourceRange range = kFirstSubresource);

private:
    friend class FrameGraph;
    using Builder::Builder;
};

} // namespace vulchovy::render::fg
