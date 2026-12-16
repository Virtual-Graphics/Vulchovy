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

} // namespace vulchovy::render
