#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace vulchovy::rhi {

class Device;

enum class ImageFormat {
    R8UNorm,
    RG8UNorm,
    RGBA8UNorm,
    RGBA8SRGB,
    R16Float,
    RG16Float,
    RGBA16Float,
    R32Float,
    RG32Float,
    RGBA32Float,
    R32UInt,
    D24UNormS8UInt,
    D32Float,
    BC1_RGBA_UNorm,
    BC1_RGBA_SRGB,
    BC3_RGBA_UNorm,
    BC3_RGBA_SRGB,
    BC4_R_UNorm,
    BC5_RG_UNorm,
    BC7_RGBA_UNorm,
    BC7_RGBA_SRGB,
};

constexpr bool is_depth_format(ImageFormat format) noexcept {
    return format == ImageFormat::D24UNormS8UInt || format == ImageFormat::D32Float;
}

constexpr bool is_compressed_format(ImageFormat format) noexcept {
    switch (format) {
        case ImageFormat::BC1_RGBA_UNorm:
        case ImageFormat::BC1_RGBA_SRGB:
        case ImageFormat::BC3_RGBA_UNorm:
        case ImageFormat::BC3_RGBA_SRGB:
        case ImageFormat::BC4_R_UNorm:
        case ImageFormat::BC5_RG_UNorm:
        case ImageFormat::BC7_RGBA_UNorm:
        case ImageFormat::BC7_RGBA_SRGB:
            return true;
        default:
            return false;
    }
}

constexpr std::uint32_t compressed_block_bytes(ImageFormat format) noexcept {
    switch (format) {
        case ImageFormat::BC1_RGBA_UNorm:
        case ImageFormat::BC1_RGBA_SRGB:
        case ImageFormat::BC4_R_UNorm:
            return 8u;
        case ImageFormat::BC3_RGBA_UNorm:
        case ImageFormat::BC3_RGBA_SRGB:
        case ImageFormat::BC5_RG_UNorm:
        case ImageFormat::BC7_RGBA_UNorm:
        case ImageFormat::BC7_RGBA_SRGB:
            return 16u;
        default:
            return 0u;
    }
}

constexpr bool is_uint_format(ImageFormat format) noexcept {
    return format == ImageFormat::R32UInt;
}

constexpr bool has_stencil_format(ImageFormat format) noexcept {
    return format == ImageFormat::D24UNormS8UInt;
}

enum class ImageDimension { D1, D2, D3 };

enum class ImageUsage : std::uint32_t {
    None = 0,
    Sampled = 1u << 0,
    Storage = 1u << 1,
    ColorAttachment = 1u << 2,
    DepthStencilAttachment = 1u << 3,
    TransferSource = 1u << 4,
    TransferDestination = 1u << 5,
};

constexpr ImageUsage operator|(ImageUsage lhs, ImageUsage rhs) noexcept {
    return static_cast<ImageUsage>(static_cast<std::uint32_t>(lhs) | static_cast<std::uint32_t>(rhs));
}

constexpr bool has_usage(ImageUsage value, ImageUsage required) noexcept {
    const auto bits = static_cast<std::uint32_t>(value);
    const auto mask = static_cast<std::uint32_t>(required);
    return (bits & mask) == mask;
}

struct Extent3D {
    std::uint32_t width = 1;
    std::uint32_t height = 1;
    std::uint32_t depth = 1;

    bool operator==(const Extent3D&) const = default;
};

struct ImageDesc {
    ImageDimension dimension = ImageDimension::D2;
    ImageFormat format = ImageFormat::RGBA8UNorm;
    Extent3D extent;
    std::uint32_t mip_levels = 1;
    std::uint32_t array_layers = 1;
    std::uint32_t samples = 1;
    ImageUsage usage = ImageUsage::Sampled;
    bool cube_compatible = false;
    std::string debug_name;

    bool operator==(const ImageDesc&) const = default;
};

struct ImageUpload {
    std::uint32_t mip_level = 0;
    std::uint32_t array_layer = 0;
    std::span<const std::byte> bytes;
    // Zero means tightly packed. Explicit pitches must contain whole pixels.
    std::size_t row_pitch_bytes = 0;
};

// Storage is immutable; the device and graphics context must outlive the resource.
class Image {
public:
    virtual ~Image() = default;
    virtual const ImageDesc& desc() const noexcept = 0;
    virtual const Device& device() const noexcept = 0;
};

} // namespace vulchovy::rhi
