#pragma once

#include "rhi/image_view.h"
#include "rhi/opengl/image.h"

#include <memory>

namespace vulchovy::rhi::gl {

class ImageView final : public rhi::ImageView, private Object {
public:
    ImageView(std::shared_ptr<Image> image, const ImageViewDesc& desc);
    ImageView(const ImageView&) = delete;
    ImageView& operator=(const ImageView&) = delete;

    const ImageViewDesc& desc() const noexcept override { return desc_; }
    const rhi::Image& image() const noexcept override { return *image_; }
    std::shared_ptr<rhi::Image> image_ptr() const noexcept override { return image_; }
    const rhi::Device& device() const noexcept override { return image_->device(); }
    GLuint native_texture() const noexcept { return id_; }

private:
    std::shared_ptr<Image> image_;
    ImageViewDesc desc_;
};

const ImageView& require_opengl_image_view(const rhi::ImageView& view);

} // namespace vulchovy::rhi::gl
