#pragma once

#include <cstdint>
#include <vector>

namespace vulchovy::render {

enum class TextureFormat : std::uint32_t {
    RGBA8_UNORM = 1,
    RGBA8_SRGB  = 2,
    RGBA32Float = 3,
};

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
    std::uint32_t width_      = 0;
    std::uint32_t height_     = 0;
    TextureFormat format_     = TextureFormat::RGBA8_SRGB;
    TextureWrap   wrap_u_     = TextureWrap::ClampToEdge;
    TextureWrap   wrap_v_     = TextureWrap::ClampToEdge;
    TextureFilter min_filter_       = TextureFilter::Linear;
    TextureFilter mag_filter_       = TextureFilter::Linear;
    bool          generate_mipmaps_ = true;
    float         max_anisotropy_   = 16.0f;
    std::vector<std::uint8_t> pixels_;
};

} // namespace vulchovy::render
