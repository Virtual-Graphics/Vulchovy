#include "render/resources/texture.h"

#include "rhi/device.h"

#include <limits>

namespace vulchovy::render {

std::unique_ptr<Texture> Texture::create_rgba8_2d(rhi::Device& device, std::uint32_t width, std::uint32_t height,
                                                std::span<const std::uint8_t> pixels, const rhi::SamplerDesc& sampler) {
    if (width == 0 || height == 0) {
        throw std::invalid_argument("Texture dimensions must be non-zero");
    }
    const auto pixel_count = std::uint64_t{ width } * height;
    if (pixel_count > std::numeric_limits<std::uint64_t>::max() / 4) {
        throw std::invalid_argument("Texture is too large");
    }
    if (pixels.size() != pixel_count * 4) {
        throw std::invalid_argument("Texture pixel data has an invalid size");
    }

    auto image = device.create_image({ .format = rhi::ImageFormat::RGBA8UNorm,
                                       .extent = { width, height, 1 },
                                       .usage = rhi::ImageUsage::Sampled | rhi::ImageUsage::TransferDestination });
    device.upload_image(*image, { .bytes = std::as_bytes(pixels) });
    auto view = device.create_default_image_view(std::move(image), rhi::ImageViewUsage::Sampled);
    return std::make_unique<Texture>(std::move(view), device.create_sampler(sampler));
}

} // namespace vulchovy::render
