#pragma once

#include "rhi/image.h"

namespace vulchovy::rhi {

enum class ImageViewType { D1, D1Array, D2, D2Array, D3, Cube, CubeArray };
enum class ImageViewUsage { Sampled, Storage, ColorAttachment, DepthStencilAttachment };
enum class ImageAspect   { Color, Depth, Stencil, DepthStencil };

struct ImageSubresourceRange {
    std::uint32_t base_mip_level    = 0;
    std::uint32_t mip_level_count   = 1;
    std::uint32_t base_array_layer  = 0;
    std::uint32_t array_layer_count = 1;
};

struct ImageViewDesc {
    ImageViewType type = ImageViewType::D2;
    ImageViewUsage kind = ImageViewUsage::Sampled;
    ImageFormat format = ImageFormat::RGBA8UNorm;
    ImageAspect aspect = ImageAspect::Color;
    
    ImageSubresourceRange range;
    std::string debug_name;
};

// A view retains its image; kind describes descriptor usage, not resource state.
class ImageView {
public:
    virtual ~ImageView() = default;
    virtual const ImageViewDesc& desc() const noexcept = 0;
    virtual const Image& image() const noexcept = 0;
    virtual const Device& device() const noexcept = 0;
};

} // namespace vulchovy::rhi
