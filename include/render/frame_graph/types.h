#pragma once

#include "rhi/barrier.h"
#include "rhi/buffer.h"
#include "rhi/image.h"
#include "rhi/image_view.h"

#include <cstddef>
#include <cstdint>
#include <memory>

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

// Cross-frame persistent image handle for temporal effects (e.g. TAA history, auto-exposure).
// Populated via FrameGraph::export_image() and re-imported next frame via FrameGraph::import_image().
struct PersistentImage {
    std::shared_ptr<rhi::Image> image;
    rhi::ResourceUsage          last_usage = rhi::ResourceUsage::Undefined;

    explicit operator bool() const noexcept { return image != nullptr; }
    void reset() noexcept {
        image.reset();
        last_usage = rhi::ResourceUsage::Undefined;
    }
};

enum class PassType : std::uint8_t {
    Graphics = 0,
    Compute,
    Transfer,
    Custom,
};

} // namespace vulchovy::render::fg
