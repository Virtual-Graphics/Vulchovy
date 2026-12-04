#pragma once

#include "rhi/image_view.h"
#include "rhi/sampler.h"

#include <memory>
#include <stdexcept>
#include <utility>

namespace vulchovy::render {

class Texture {
public:
    Texture(std::shared_ptr<rhi::ImageView> view, std::shared_ptr<rhi::Sampler> sampler)
            : view_(std::move(view)), sampler_(std::move(sampler)) {
        if (!view_ || !sampler_ || view_->desc().kind != rhi::ImageViewKind::Sampled) {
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
