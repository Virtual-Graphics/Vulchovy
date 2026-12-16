#pragma once

#include "rhi/image.h"
#include "rhi/opengl/object.h"

#include <string_view>

namespace vulchovy::rhi {
struct DeviceLimits;
}

namespace vulchovy::rhi::gl {

struct ImageFormatInfo {
    GLenum internal_format;
    GLenum pixel_format;
    GLenum pixel_type;
    std::uint32_t bytes_per_pixel;
    bool is_depth = false;
    bool has_stencil = false;
    bool is_compressed = false;
    std::uint32_t block_bytes = 0;
};

ImageFormatInfo image_format_info(ImageFormat format);
bool supports_image_desc(const ImageDesc& desc, const DeviceLimits& limits);
void label_texture(GLuint texture, std::string_view name);

class Image final : public rhi::Image, private Object {
public:
    Image(const rhi::Device& device, const ImageDesc& desc);
    Image(const Image&) = delete;
    Image& operator=(const Image&) = delete;

    const ImageDesc& desc() const noexcept override { return desc_; }
    const rhi::Device& device() const noexcept override { return *device_; }
    GLuint native_texture() const noexcept { return id_; }

private:
    const rhi::Device* device_;
    ImageDesc desc_;
};

const Image& require_opengl_image(const rhi::Image& image);
void upload_image_data(const Image& image, const ImageUpload& upload);

} // namespace vulchovy::rhi::gl
