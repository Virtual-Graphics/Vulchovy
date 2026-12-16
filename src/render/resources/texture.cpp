#include "render/resources/texture.h"

#include "rhi/device.h"

#include <algorithm>
#include <bit>
#include <limits>

namespace vulchovy::render {
namespace {

std::unique_ptr<Texture> create_2d_texture(rhi::Device& device, std::uint32_t width, std::uint32_t height,
                                           rhi::ImageFormat format, std::uint32_t bytes_per_pixel,
                                           std::span<const std::byte> bytes, const rhi::SamplerDesc& sampler,
                                           bool generate_mipmaps) {
    if (width == 0 || height == 0) {
        throw std::invalid_argument("Texture dimensions must be non-zero");
    }
    const auto pixel_count = std::uint64_t{ width } * height;
    if (pixel_count > std::numeric_limits<std::uint64_t>::max() / bytes_per_pixel) {
        throw std::invalid_argument("Texture is too large");
    }
    if (bytes.size() != pixel_count * bytes_per_pixel) {
        throw std::invalid_argument("Texture pixel data has an invalid size");
    }

    const std::uint32_t mip_levels = generate_mipmaps ? std::bit_width(std::max(width, height)) : 1u;

    auto image = device.create_image({
        .format     = format,
        .extent     = { width, height, 1 },
        .mip_levels = mip_levels,
        .usage      = rhi::ImageUsage::Sampled | rhi::ImageUsage::TransferDestination,
    });
    device.upload_image(*image, { .bytes = bytes });
    if (mip_levels > 1u) {
        device.generate_mipmaps(*image);
    }
    auto view = device.create_default_image_view(std::move(image), rhi::ImageViewUsage::Sampled);
    return std::make_unique<Texture>(std::move(view), device.create_sampler(sampler));
}

} // namespace

std::unique_ptr<Texture> Texture::create_rgba8_2d(rhi::Device& device, std::uint32_t width, std::uint32_t height,
                                                  std::span<const std::uint8_t> pixels, const rhi::SamplerDesc& sampler,
                                                  bool generate_mipmaps) {
    return create_2d_texture(device, width, height, rhi::ImageFormat::RGBA8UNorm, 4, std::as_bytes(pixels), sampler,
                             generate_mipmaps);
}

std::unique_ptr<Texture> Texture::create_rgba8_srgb_2d(rhi::Device& device, std::uint32_t width, std::uint32_t height,
                                                       std::span<const std::uint8_t> pixels, const rhi::SamplerDesc& sampler,
                                                       bool generate_mipmaps) {
    return create_2d_texture(device, width, height, rhi::ImageFormat::RGBA8SRGB, 4, std::as_bytes(pixels), sampler,
                             generate_mipmaps);
}

std::unique_ptr<Texture> Texture::create_rgba32f_2d(rhi::Device& device, std::uint32_t width, std::uint32_t height,
                                                    std::span<const std::byte> bytes, const rhi::SamplerDesc& sampler,
                                                    bool generate_mipmaps) {
    return create_2d_texture(device, width, height, rhi::ImageFormat::RGBA32Float, 16, bytes, sampler, generate_mipmaps);
}

std::unique_ptr<Texture> Texture::create_2d(rhi::Device& device, const TextureData& data,
                                            const rhi::SamplerDesc& sampler) {
    if (data.width_ == 0 || data.height_ == 0) {
        throw std::invalid_argument("Texture dimensions must be non-zero");
    }
    const std::uint32_t max_mips   = std::bit_width(std::max(data.width_, data.height_));
    const std::uint32_t input_mips = std::max(data.mip_levels_, 1u);
    if (input_mips > max_mips) {
        throw std::invalid_argument("Texture mip level count exceeds maximum for dimensions");
    }

    rhi::ImageFormat rhi_format{};
    switch (data.format_) {
        case TextureFormat::RGBA8_UNORM:    rhi_format = rhi::ImageFormat::RGBA8UNorm; break;
        case TextureFormat::RGBA8_SRGB:     rhi_format = rhi::ImageFormat::RGBA8SRGB; break;
        case TextureFormat::RGBA32Float:    rhi_format = rhi::ImageFormat::RGBA32Float; break;
        case TextureFormat::BC1_RGBA_UNORM: rhi_format = rhi::ImageFormat::BC1_RGBA_UNorm; break;
        case TextureFormat::BC1_RGBA_SRGB:  rhi_format = rhi::ImageFormat::BC1_RGBA_SRGB; break;
        case TextureFormat::BC3_RGBA_UNORM: rhi_format = rhi::ImageFormat::BC3_RGBA_UNorm; break;
        case TextureFormat::BC3_RGBA_SRGB:  rhi_format = rhi::ImageFormat::BC3_RGBA_SRGB; break;
        case TextureFormat::BC4_R_UNORM:    rhi_format = rhi::ImageFormat::BC4_R_UNorm; break;
        case TextureFormat::BC5_RG_UNORM:   rhi_format = rhi::ImageFormat::BC5_RG_UNorm; break;
        case TextureFormat::BC7_RGBA_UNORM: rhi_format = rhi::ImageFormat::BC7_RGBA_UNorm; break;
        case TextureFormat::BC7_RGBA_SRGB:  rhi_format = rhi::ImageFormat::BC7_RGBA_SRGB; break;
        default:
            throw std::invalid_argument("Unsupported texture format");
    }

    const std::size_t expected_bytes = texture_total_byte_size(data.format_, data.width_, data.height_, input_mips);
    if (data.pixels_.size() != expected_bytes) {
        throw std::invalid_argument("Texture pixel data has an invalid size");
    }

    const bool compressed          = is_compressed_texture_format(data.format_);
    const bool should_generate     = !compressed && input_mips == 1u && data.generate_mipmaps_;
    const std::uint32_t alloc_mips = should_generate ? max_mips : input_mips;

    auto image = device.create_image({
        .format     = rhi_format,
        .extent     = { data.width_, data.height_, 1 },
        .mip_levels = alloc_mips,
        .usage      = rhi::ImageUsage::Sampled | rhi::ImageUsage::TransferDestination,
    });

    const auto all_bytes = std::as_bytes(std::span{ data.pixels_ });
    std::size_t offset   = 0;
    for (std::uint32_t mip = 0; mip < input_mips; ++mip) {
        const std::size_t mip_bytes = texture_mip_byte_size(data.format_, data.width_, data.height_, mip);
        device.upload_image(*image, {
            .mip_level = mip,
            .bytes     = all_bytes.subspan(offset, mip_bytes),
        });
        offset += mip_bytes;
    }

    if (should_generate && alloc_mips > 1u) {
        device.generate_mipmaps(*image);
    }

    auto view = device.create_default_image_view(std::move(image), rhi::ImageViewUsage::Sampled);
    return std::make_unique<Texture>(std::move(view), device.create_sampler(sampler));
}

} // namespace vulchovy::render
