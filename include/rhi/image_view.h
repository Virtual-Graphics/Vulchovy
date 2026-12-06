#pragma once

#include "rhi/image.h"

#include <memory>

namespace vulchovy::rhi {

enum class ImageViewType { D1, D1Array, D2, D2Array, D3, Cube, CubeArray };
enum class ImageViewUsage { Sampled, Storage, ColorAttachment, DepthStencilAttachment };
enum class ImageAspect   { Color, Depth, Stencil, DepthStencil };

inline constexpr std::uint32_t kRemainingMipLevels   = 0xFFFFFFFFu;
inline constexpr std::uint32_t kRemainingArrayLayers = 0xFFFFFFFFu;

struct ImageSubresourceRange {
    std::uint32_t base_mip_level    = 0;
    std::uint32_t mip_level_count   = 1;
    std::uint32_t base_array_layer  = 0;
    std::uint32_t array_layer_count = 1;

    bool operator==(const ImageSubresourceRange&) const = default;
};

inline constexpr ImageSubresourceRange kAllSubresources{
    .base_mip_level    = 0,
    .mip_level_count   = kRemainingMipLevels,
    .base_array_layer  = 0,
    .array_layer_count = kRemainingArrayLayers,
};

inline constexpr ImageSubresourceRange kFirstSubresource{
    .base_mip_level    = 0,
    .mip_level_count   = 1,
    .base_array_layer  = 0,
    .array_layer_count = 1,
};

constexpr ImageSubresourceRange subresource_mip(std::uint32_t mip, std::uint32_t layer = 0) noexcept {
    return { .base_mip_level = mip, .mip_level_count = 1, .base_array_layer = layer, .array_layer_count = 1 };
}

constexpr ImageSubresourceRange subresource_layer(std::uint32_t layer, std::uint32_t mip = 0) noexcept {
    return { .base_mip_level = mip, .mip_level_count = 1, .base_array_layer = layer, .array_layer_count = 1 };
}

struct ImageViewDesc {
    ImageViewType type = ImageViewType::D2;
    ImageViewUsage kind = ImageViewUsage::Sampled;
    ImageFormat format = ImageFormat::RGBA8UNorm;
    ImageAspect aspect = ImageAspect::Color;
    
    ImageSubresourceRange range;
    std::string debug_name;

    bool operator==(const ImageViewDesc&) const = default;
};

// A view retains its image; kind describes descriptor usage, not resource state.
class ImageView {
public:
    virtual ~ImageView() = default;
    virtual const ImageViewDesc& desc() const noexcept = 0;
    virtual const Image& image() const noexcept = 0;
    virtual std::shared_ptr<Image> image_ptr() const noexcept = 0;
    virtual const Device& device() const noexcept = 0;
};

} // namespace vulchovy::rhi
