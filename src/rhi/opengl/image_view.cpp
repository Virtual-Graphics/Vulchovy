#include "rhi/opengl/image_view.h"

#include <stdexcept>
#include <utility>

namespace vulchovy::rhi::gl {
namespace {

void validate_view(const Image& image, const ImageViewDesc& desc) {
    const auto& source = image.desc();
    const auto& range = desc.range;
    const bool valid_type_and_layers = [&]() {
        if (desc.type == ImageViewType::Cube) {
            return source.cube_compatible && range.base_array_layer == 0 && range.array_layer_count == 6;
        }
        if (desc.type == ImageViewType::D2Array) {
            return !source.cube_compatible &&
                   range.array_layer_count >= 1 &&
                   range.base_array_layer < source.array_layers &&
                   range.array_layer_count <= source.array_layers - range.base_array_layer;
        }
        if (desc.type == ImageViewType::D2) {
            return range.array_layer_count == 1 && range.base_array_layer < source.array_layers;
        }
        return false;
    }();
    if (!valid_type_and_layers || desc.format != source.format ||
        range.base_mip_level >= source.mip_levels || range.mip_level_count == 0 ||
        range.mip_level_count > source.mip_levels - range.base_mip_level) {
        throw std::invalid_argument("Unsupported image view type, format, or subresource range");
    }

    ImageUsage required;
    const auto info = image_format_info(desc.format);
    switch (desc.kind) {
    case ImageViewUsage::Sampled:
        required = ImageUsage::Sampled;
        if (desc.aspect != (info.is_depth ? ImageAspect::Depth : ImageAspect::Color)) {
            throw std::invalid_argument("Sampled image views require the color or depth aspect");
        }
        break;
    case ImageViewUsage::Storage:
        required = ImageUsage::Storage;
        if (info.is_depth || desc.aspect != ImageAspect::Color || desc.format == ImageFormat::RGBA8SRGB) {
            throw std::invalid_argument("Storage image views require a supported linear color format");
        }
        break;
    case ImageViewUsage::ColorAttachment:
        required = ImageUsage::ColorAttachment;
        if (info.is_depth || desc.aspect != ImageAspect::Color) {
            throw std::invalid_argument("Color attachment views require a color aspect");
        }
        break;
    case ImageViewUsage::DepthStencilAttachment:
        required = ImageUsage::DepthStencilAttachment;
        if (!info.is_depth ||
            (desc.aspect != ImageAspect::Depth && !(info.has_stencil && desc.aspect == ImageAspect::DepthStencil))) {
            throw std::invalid_argument("Depth attachment views require compatible depth/stencil aspects");
        }
        break;
    default:
        throw std::invalid_argument("Unknown image view kind");
    }
    
    if (!has_usage(source.usage, required))
        throw std::invalid_argument("Image was not created with the requested view usage");
    if (desc.kind != ImageViewUsage::Sampled && range.mip_level_count != 1) {
        throw std::invalid_argument("Storage and attachment views expose exactly one mip level");
    }
}

} // namespace

ImageView::ImageView(std::shared_ptr<Image> image, const ImageViewDesc& desc)
    : Object([](GLuint id) { glDeleteTextures(1, &id); }), image_(std::move(image)), desc_(desc) {
    if (!image_) {
        throw std::invalid_argument("An image view requires an image");
    }
    validate_view(*image_, desc_);

    // Texture views require an unused name, not an existing texture object.
    glGenTextures(1, &id_);
    if (!id_) { 
        throw std::runtime_error("Could not create OpenGL image view");
    }
    const GLenum target = desc_.type == ImageViewType::Cube
        ? GL_TEXTURE_CUBE_MAP
        : (desc_.type == ImageViewType::D2Array ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D);
    glTextureView(id_, target, image_->native_texture(), image_format_info(desc_.format).internal_format,
                  desc_.range.base_mip_level, desc_.range.mip_level_count,
                  desc_.range.base_array_layer, desc_.range.array_layer_count);
    if (!glIsTexture(id_)){ 
        throw std::runtime_error("Could not initialize OpenGL image view");
    }
    
    // Levels are numbered relative to the view, rather than the source image.
    glTextureParameteri(id_, GL_TEXTURE_BASE_LEVEL, 0);
    glTextureParameteri(id_, GL_TEXTURE_MAX_LEVEL, static_cast<GLint>(desc_.range.mip_level_count - 1));
    if (desc_.format == ImageFormat::D24UNormS8UInt && desc_.kind == ImageViewUsage::Sampled) {
        glTextureParameteri(id_, GL_DEPTH_STENCIL_TEXTURE_MODE, GL_DEPTH_COMPONENT);
    }
    label_texture(id_, desc_.debug_name);
}

const ImageView& require_opengl_image_view(const rhi::ImageView& view) {
    const auto* result = dynamic_cast<const ImageView*>(&view);
    if (!result)
        throw std::invalid_argument("Image view does not use OpenGL");
    return *result;
}

} // namespace vulchovy::rhi::gl
