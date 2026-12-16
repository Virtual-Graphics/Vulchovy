#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vulchovy::render {

enum class TextureFormat : std::uint32_t {
    RGBA8_UNORM     = 1,
    RGBA8_SRGB      = 2,
    RGBA32Float     = 3,
    BC1_RGBA_UNORM  = 4,
    BC1_RGBA_SRGB   = 5,
    BC3_RGBA_UNORM  = 6,
    BC3_RGBA_SRGB   = 7,
    BC4_R_UNORM     = 8,
    BC5_RG_UNORM    = 9,
    BC7_RGBA_UNORM  = 10,
    BC7_RGBA_SRGB   = 11,
};

constexpr bool is_compressed_texture_format(TextureFormat format) noexcept {
    switch (format) {
        case TextureFormat::BC1_RGBA_UNORM:
        case TextureFormat::BC1_RGBA_SRGB:
        case TextureFormat::BC3_RGBA_UNORM:
        case TextureFormat::BC3_RGBA_SRGB:
        case TextureFormat::BC4_R_UNORM:
        case TextureFormat::BC5_RG_UNORM:
        case TextureFormat::BC7_RGBA_UNORM:
        case TextureFormat::BC7_RGBA_SRGB:
            return true;
        default:
            return false;
    }
}

constexpr std::uint32_t texture_format_block_bytes(TextureFormat format) noexcept {
    switch (format) {
        case TextureFormat::BC1_RGBA_UNORM:
        case TextureFormat::BC1_RGBA_SRGB:
        case TextureFormat::BC4_R_UNORM:
            return 8u;
        case TextureFormat::BC3_RGBA_UNORM:
        case TextureFormat::BC3_RGBA_SRGB:
        case TextureFormat::BC5_RG_UNORM:
        case TextureFormat::BC7_RGBA_UNORM:
        case TextureFormat::BC7_RGBA_SRGB:
            return 16u;
        default:
            return 0u;
    }
}

constexpr std::uint32_t texture_format_bytes_per_pixel(TextureFormat format) noexcept {
    switch (format) {
        case TextureFormat::RGBA8_UNORM:
        case TextureFormat::RGBA8_SRGB:
            return 4u;
        case TextureFormat::RGBA32Float:
            return 16u;
        default:
            return 0u;
    }
}

constexpr std::size_t texture_mip_byte_size(TextureFormat format, std::uint32_t width, std::uint32_t height,
                                            std::uint32_t mip) noexcept {
    const std::uint32_t mw = std::max(1u, width >> mip);
    const std::uint32_t mh = std::max(1u, height >> mip);
    if (is_compressed_texture_format(format)) {
        const std::size_t bx = (static_cast<std::size_t>(mw) + 3u) / 4u;
        const std::size_t by = (static_cast<std::size_t>(mh) + 3u) / 4u;
        return bx * by * texture_format_block_bytes(format);
    }
    return static_cast<std::size_t>(mw) * static_cast<std::size_t>(mh) * texture_format_bytes_per_pixel(format);
}

constexpr std::size_t texture_total_byte_size(TextureFormat format, std::uint32_t width, std::uint32_t height,
                                              std::uint32_t mip_levels) noexcept {
    std::size_t total = 0;
    for (std::uint32_t mip = 0; mip < mip_levels; ++mip) {
        total += texture_mip_byte_size(format, width, height, mip);
    }
    return total;
}

enum class TextureWrap : std::uint8_t {
    Repeat         = 0,
    MirroredRepeat = 1,
    ClampToEdge    = 2,
};

enum class TextureFilter : std::uint8_t {
    Nearest = 0,
    Linear  = 1,
};

struct TextureData {
    std::uint32_t width_            = 0;
    std::uint32_t height_           = 0;
    std::uint32_t mip_levels_       = 1;
    TextureFormat format_           = TextureFormat::RGBA8_SRGB;
    TextureWrap   wrap_u_           = TextureWrap::ClampToEdge;
    TextureWrap   wrap_v_           = TextureWrap::ClampToEdge;
    TextureFilter min_filter_       = TextureFilter::Linear;
    TextureFilter mag_filter_       = TextureFilter::Linear;
    bool          generate_mipmaps_ = true;
    float         max_anisotropy_   = 16.0f;
    std::vector<std::uint8_t> pixels_;
};

} // namespace vulchovy::render
