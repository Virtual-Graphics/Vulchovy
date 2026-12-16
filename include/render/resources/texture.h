#pragma once

#include "render/resources/texture_data.h"
#include "rhi/image_view.h"
#include "rhi/sampler.h"

#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
#include <utility>

namespace vulchovy::render {

class Texture {
public:
    static std::unique_ptr<Texture> create_rgba8_2d(rhi::Device& device, std::uint32_t width, std::uint32_t height,
                                                  std::span<const std::uint8_t> pixels,
                                                  const rhi::SamplerDesc& sampler = {
                                                      .address_u = rhi::AddressMode::ClampToEdge,
                                                      .address_v = rhi::AddressMode::ClampToEdge,
                                                      .address_w = rhi::AddressMode::ClampToEdge,
                                                  },
                                                  bool generate_mipmaps = false);
    static std::unique_ptr<Texture> create_rgba8_srgb_2d(rhi::Device& device, std::uint32_t width, std::uint32_t height,
                                                       std::span<const std::uint8_t> pixels,
                                                       const rhi::SamplerDesc& sampler = {
                                                           .address_u = rhi::AddressMode::ClampToEdge,
                                                           .address_v = rhi::AddressMode::ClampToEdge,
                                                           .address_w = rhi::AddressMode::ClampToEdge,
                                                       },
                                                       bool generate_mipmaps = false);
    static std::unique_ptr<Texture> create_rgba32f_2d(rhi::Device& device, std::uint32_t width, std::uint32_t height,
                                                    std::span<const std::byte> bytes,
                                                    const rhi::SamplerDesc& sampler = {
                                                        .address_u = rhi::AddressMode::ClampToEdge,
                                                        .address_v = rhi::AddressMode::ClampToEdge,
                                                        .address_w = rhi::AddressMode::ClampToEdge,
                                                    },
                                                    bool generate_mipmaps = false);
    static std::unique_ptr<Texture> create_2d(rhi::Device& device, const TextureData& data,
                                              const rhi::SamplerDesc& sampler);

    Texture(std::shared_ptr<rhi::ImageView> view, std::shared_ptr<rhi::Sampler> sampler)
            : view_(std::move(view)),
              sampler_(std::move(sampler)) {
        if (!view_ || !sampler_ || view_->desc().kind != rhi::ImageViewUsage::Sampled) {
            throw std::invalid_argument("Texture needs a sampled image view and sampler");
        }
        if (&view_->device() != &sampler_->device()) {
            throw std::invalid_argument("Texture view and sampler belong to different devices");
        }
    }

    const rhi::ImageView& view() const { return *view_; }
    const rhi::Sampler& sampler() const { return *sampler_; }

private:
    std::shared_ptr<rhi::ImageView> view_;
    std::shared_ptr<rhi::Sampler> sampler_;
};

} // namespace vulchovy::render
