#include "rhi/opengl/image.h"

#include "rhi/device.h"

#include <algorithm>
#include <array>
#include <bit>
#include <limits>
#include <stdexcept>

#ifndef GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT1_EXT 0x83F1
#endif
#ifndef GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT
#define GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT 0x8C4D
#endif
#ifndef GL_COMPRESSED_RGBA_S3TC_DXT5_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT 0x83F3
#endif
#ifndef GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT
#define GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT 0x8C4F
#endif

namespace vulchovy::rhi::gl {

ImageFormatInfo image_format_info(ImageFormat format) {
    switch (format) {
    case ImageFormat::R8UNorm:
        return { GL_R8, GL_RED, GL_UNSIGNED_BYTE, 1 };
    case ImageFormat::RG8UNorm:
        return { GL_RG8, GL_RG, GL_UNSIGNED_BYTE, 2 };
    case ImageFormat::RGBA8UNorm:
        return { GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 4 };
    case ImageFormat::RGBA8SRGB:
        return { GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE, 4 };
    case ImageFormat::R16Float:
        return { GL_R16F, GL_RED, GL_HALF_FLOAT, 2 };
    case ImageFormat::RG16Float:
        return { GL_RG16F, GL_RG, GL_HALF_FLOAT, 4 };
    case ImageFormat::RGBA16Float:
        return { GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, 8 };
    case ImageFormat::R32Float:
        return { GL_R32F, GL_RED, GL_FLOAT, 4 };
    case ImageFormat::RG32Float:
        return { GL_RG32F, GL_RG, GL_FLOAT, 8 };
    case ImageFormat::RGBA32Float:
        return { GL_RGBA32F, GL_RGBA, GL_FLOAT, 16 };
    case ImageFormat::R32UInt:
        return { GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, 4 };
    case ImageFormat::D24UNormS8UInt:
        return { GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, 4, true, true };
    case ImageFormat::D32Float:
        return { GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT, 4, true };
    case ImageFormat::BC1_RGBA_UNorm:
        return { GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, 0, 0, 0, false, false, true, 8 };
    case ImageFormat::BC1_RGBA_SRGB:
        return { GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT, 0, 0, 0, false, false, true, 8 };
    case ImageFormat::BC3_RGBA_UNorm:
        return { GL_COMPRESSED_RGBA_S3TC_DXT5_EXT, 0, 0, 0, false, false, true, 16 };
    case ImageFormat::BC3_RGBA_SRGB:
        return { GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT, 0, 0, 0, false, false, true, 16 };
    case ImageFormat::BC4_R_UNorm:
        return { GL_COMPRESSED_RED_RGTC1, 0, 0, 0, false, false, true, 8 };
    case ImageFormat::BC5_RG_UNorm:
        return { GL_COMPRESSED_RG_RGTC2, 0, 0, 0, false, false, true, 16 };
    case ImageFormat::BC7_RGBA_UNorm:
        return { GL_COMPRESSED_RGBA_BPTC_UNORM, 0, 0, 0, false, false, true, 16 };
    case ImageFormat::BC7_RGBA_SRGB:
        return { GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM, 0, 0, 0, false, false, true, 16 };
    }
    throw std::invalid_argument("Unknown image format");
}

bool supports_image_desc(const ImageDesc& desc, const DeviceLimits& limits) {
    
    constexpr auto all_usage = ImageUsage::Sampled | ImageUsage::Storage | ImageUsage::ColorAttachment |
                               ImageUsage::DepthStencilAttachment | ImageUsage::TransferSource | ImageUsage::TransferDestination;
    const auto usage_bits = static_cast<std::uint32_t>(desc.usage);
    const auto size_limit = std::min(limits.max_texture_size, static_cast<std::uint32_t>(std::numeric_limits<GLsizei>::max()));
    const bool valid_layers = desc.cube_compatible
        ? (desc.array_layers == 6 && desc.extent.width == desc.extent.height)
        : (desc.array_layers >= 1 && desc.array_layers <= limits.max_array_texture_layers);
    if (desc.dimension != ImageDimension::D2 || desc.extent.width == 0 || desc.extent.height == 0 || desc.extent.depth != 1 ||
        desc.extent.width > size_limit || desc.extent.height > size_limit ||
        !valid_layers || desc.samples != 1 ||
        desc.mip_levels == 0 || desc.mip_levels > std::bit_width(std::max(desc.extent.width, desc.extent.height)) ||
        usage_bits == 0 || (usage_bits & ~static_cast<std::uint32_t>(all_usage)) != 0) {
        return false;
    }

    ImageFormatInfo info{};
    try {
        info = image_format_info(desc.format);
    } catch (const std::invalid_argument&) {
        return false;
    }

    if (info.is_compressed &&
        (has_usage(desc.usage, ImageUsage::ColorAttachment) ||
         has_usage(desc.usage, ImageUsage::DepthStencilAttachment) ||
         has_usage(desc.usage, ImageUsage::Storage))) {
        return false;
    }
    if ((info.is_depth && has_usage(desc.usage, ImageUsage::ColorAttachment)) ||
        (!info.is_depth && has_usage(desc.usage, ImageUsage::DepthStencilAttachment))) {
        return false;
    }
    if (has_usage(desc.usage, ImageUsage::Storage) && (info.is_depth || desc.format == ImageFormat::RGBA8SRGB)) {
        return false;
    }
    if ((has_usage(desc.usage, ImageUsage::ColorAttachment) || has_usage(desc.usage, ImageUsage::DepthStencilAttachment)) &&
        (desc.extent.width > limits.max_render_target_width || desc.extent.height > limits.max_render_target_height)) {
        return false;
    }

    const GLenum target = desc.cube_compatible
        ? GL_TEXTURE_CUBE_MAP
        : (desc.array_layers > 1 ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D);
    GLint supported = GL_FALSE;
    glGetInternalformativ(target, info.internal_format, GL_INTERNALFORMAT_SUPPORTED, 1, &supported);
    if (supported != GL_TRUE) {
        return false;
    }
    if (has_usage(desc.usage, ImageUsage::ColorAttachment) || has_usage(desc.usage, ImageUsage::DepthStencilAttachment)) {
        glGetInternalformativ(target, info.internal_format, GL_FRAMEBUFFER_RENDERABLE, 1, &supported);
        if (supported != GL_FULL_SUPPORT && supported != GL_CAVEAT_SUPPORT) {
            return false;
        }
    }
    if (has_usage(desc.usage, ImageUsage::Storage)) {
        for (const auto property : { GL_SHADER_IMAGE_LOAD, GL_SHADER_IMAGE_STORE }) {
            glGetInternalformativ(target, info.internal_format, property, 1, &supported);
            if (supported != GL_FULL_SUPPORT && supported != GL_CAVEAT_SUPPORT)
                return false;
        }
    }
    return true;
}

void label_texture(GLuint texture, std::string_view name) {
    if (name.empty()) {
        return;
    }

    GLint limit = 0;
    glGetIntegerv(GL_MAX_LABEL_LENGTH, &limit);
    if (limit <= 1) {
        return;
    }
    const auto size = std::min(name.size(), static_cast<std::size_t>(limit - 1));
    glObjectLabel(GL_TEXTURE, texture, static_cast<GLsizei>(size), name.data());
}

Image::Image(const rhi::Device& device, const ImageDesc& desc)
    : Object([](GLuint id) { glDeleteTextures(1, &id); }), device_(&device), desc_(desc) {
    if (!device.supports_image(desc)) {
        throw std::invalid_argument("Unsupported image description");
    }

    const auto info = image_format_info(desc.format);
    const GLenum target = desc.cube_compatible
        ? GL_TEXTURE_CUBE_MAP
        : (desc.array_layers > 1 ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D);
    glCreateTextures(target, 1, &id_);
    if (!id_) {
        throw std::runtime_error("Could not create OpenGL image");
    }
    if (target == GL_TEXTURE_2D_ARRAY) {
        glTextureStorage3D(id_, static_cast<GLsizei>(desc.mip_levels), info.internal_format,
                           static_cast<GLsizei>(desc.extent.width), static_cast<GLsizei>(desc.extent.height),
                           static_cast<GLsizei>(desc.array_layers));
    } else {
        glTextureStorage2D(id_, static_cast<GLsizei>(desc.mip_levels), info.internal_format,
                           static_cast<GLsizei>(desc.extent.width), static_cast<GLsizei>(desc.extent.height));
    }
    
    GLint levels = 0;
    glGetTextureParameteriv(id_, GL_TEXTURE_IMMUTABLE_LEVELS, &levels);
    if (levels != static_cast<GLint>(desc.mip_levels)) {
        throw std::runtime_error("Could not allocate OpenGL image storage");
    }
    glTextureParameteri(id_, GL_TEXTURE_BASE_LEVEL, 0);
    glTextureParameteri(id_, GL_TEXTURE_MAX_LEVEL, static_cast<GLint>(desc.mip_levels - 1));
    label_texture(id_, desc.debug_name);
}

const Image& require_opengl_image(const rhi::Image& image) {
    const auto* result = dynamic_cast<const Image*>(&image);
    if (!result) {
        throw std::invalid_argument("Image does not use OpenGL");
    }

    return *result;
}

namespace {

class UnpackState {
public:
    UnpackState() {
        glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &buffer_);
        for (std::size_t i = 0; i < properties_.size(); ++i)
            glGetIntegerv(properties_[i], &values_[i]);
    }
    ~UnpackState() {
        for (std::size_t i = 0; i < properties_.size(); ++i)
            glPixelStorei(properties_[i], values_[i]);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, static_cast<GLuint>(buffer_));
    }
    UnpackState(const UnpackState&) = delete;
    UnpackState& operator=(const UnpackState&) = delete;

private:
    static constexpr std::array<GLenum, 8> properties_{
        GL_UNPACK_ALIGNMENT, GL_UNPACK_ROW_LENGTH, GL_UNPACK_SKIP_PIXELS,
        GL_UNPACK_SKIP_ROWS, GL_UNPACK_IMAGE_HEIGHT, GL_UNPACK_SKIP_IMAGES,
        GL_UNPACK_SWAP_BYTES, GL_UNPACK_LSB_FIRST
    };
    std::array<GLint, properties_.size()> values_{};
    GLint buffer_ = 0;
};

} // namespace

void upload_image_data(const Image& image, const ImageUpload& upload) {
    const auto& desc = image.desc();
    const auto info = image_format_info(desc.format);
    if (!has_usage(desc.usage, ImageUsage::TransferDestination) || info.is_depth ||
        upload.mip_level >= desc.mip_levels || upload.array_layer >= desc.array_layers) {
        throw std::invalid_argument("Image upload requires a color transfer " "destination and an existing mip/layer");
    }

    const auto width = std::max(1u, desc.extent.width >> upload.mip_level);
    const auto height = std::max(1u, desc.extent.height >> upload.mip_level);
    if (info.is_compressed) {
        if (upload.row_pitch_bytes != 0) {
            throw std::invalid_argument("Compressed image uploads must be tightly packed");
        }
        const std::size_t blocks_x       = (static_cast<std::size_t>(width) + 3u) / 4u;
        const std::size_t blocks_y       = (static_cast<std::size_t>(height) + 3u) / 4u;
        const std::size_t required_bytes = blocks_x * blocks_y * info.block_bytes;
        if (upload.bytes.size() < required_bytes || required_bytes > static_cast<std::size_t>(std::numeric_limits<GLsizei>::max())) {
            throw std::invalid_argument("Compressed image upload byte range is too small");
        }
        const UnpackState previous;
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        if (desc.cube_compatible || desc.array_layers > 1) {
            glCompressedTextureSubImage3D(image.native_texture(), static_cast<GLint>(upload.mip_level), 0, 0,
                                          static_cast<GLint>(upload.array_layer),
                                          static_cast<GLsizei>(width), static_cast<GLsizei>(height), 1,
                                          info.internal_format, static_cast<GLsizei>(required_bytes), upload.bytes.data());
        } else {
            glCompressedTextureSubImage2D(image.native_texture(), static_cast<GLint>(upload.mip_level), 0, 0,
                                          static_cast<GLsizei>(width), static_cast<GLsizei>(height),
                                          info.internal_format, static_cast<GLsizei>(required_bytes), upload.bytes.data());
        }
        return;
    }
    constexpr auto max_size = std::numeric_limits<std::size_t>::max();
    if (width > max_size / info.bytes_per_pixel) {
        throw std::invalid_argument("Image upload row is too large");
    }

    const auto row_bytes = static_cast<std::size_t>(width) * info.bytes_per_pixel;
    const auto pitch = upload.row_pitch_bytes ? upload.row_pitch_bytes : row_bytes;
    if (pitch < row_bytes || pitch % info.bytes_per_pixel != 0 || pitch / info.bytes_per_pixel > static_cast<std::size_t>(std::numeric_limits<GLint>::max()) ||
        (height > 1 && pitch > (max_size - row_bytes) / (height - 1))) {
        throw std::invalid_argument("Invalid image upload row pitch");
    }

    const auto required_bytes = static_cast<std::size_t>(height - 1) * pitch + row_bytes;
    if (upload.bytes.size() < required_bytes) {
        throw std::invalid_argument("Image upload byte range is too small");
    }

    const UnpackState previous;
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, pitch == row_bytes ? 0 : static_cast<GLint>(pitch / info.bytes_per_pixel));
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, 0);
    glPixelStorei(GL_UNPACK_SKIP_IMAGES, 0);
    glPixelStorei(GL_UNPACK_SWAP_BYTES, GL_FALSE);
    glPixelStorei(GL_UNPACK_LSB_FIRST, GL_FALSE);
    if (desc.cube_compatible || desc.array_layers > 1) {
        glTextureSubImage3D(image.native_texture(), static_cast<GLint>(upload.mip_level), 0, 0,
                            static_cast<GLint>(upload.array_layer),
                            static_cast<GLsizei>(width), static_cast<GLsizei>(height), 1,
                            info.pixel_format, info.pixel_type, upload.bytes.data());
    } else {
        glTextureSubImage2D(image.native_texture(), static_cast<GLint>(upload.mip_level), 0, 0,
                            static_cast<GLsizei>(width), static_cast<GLsizei>(height),
                            info.pixel_format, info.pixel_type, upload.bytes.data());
    }
}

} // namespace vulchovy::rhi::gl
