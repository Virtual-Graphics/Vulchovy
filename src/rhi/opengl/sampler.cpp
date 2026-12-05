#include "rhi/opengl/sampler.h"

#include <array>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace vulchovy::rhi::gl {
namespace {

GLint to_gl(Filter filter) {
    switch (filter) {
    case Filter::Nearest: return GL_NEAREST;
    case Filter::Linear: return GL_LINEAR;
    }
    throw std::invalid_argument("Invalid sampler filter");
}

GLint to_gl_min_filter(Filter filter, MipmapFilter mip_filter) {
    const GLint native_filter = to_gl(filter);
    switch (mip_filter) {
    case MipmapFilter::Nearest:
        return native_filter == GL_NEAREST ? GL_NEAREST_MIPMAP_NEAREST : GL_LINEAR_MIPMAP_NEAREST;
    case MipmapFilter::Linear:
        return native_filter == GL_NEAREST ? GL_NEAREST_MIPMAP_LINEAR : GL_LINEAR_MIPMAP_LINEAR;
    }
    throw std::invalid_argument("Invalid sampler mipmap filter");
}

GLint to_gl(AddressMode address) {
    switch (address) {
    case AddressMode::Repeat: return GL_REPEAT;
    case AddressMode::MirroredRepeat: return GL_MIRRORED_REPEAT;
    case AddressMode::ClampToEdge: return GL_CLAMP_TO_EDGE;
    case AddressMode::ClampToBorder: return GL_CLAMP_TO_BORDER;
    }
    throw std::invalid_argument("Invalid sampler address mode");
}

GLint to_gl(CompareOp compare) {
    switch (compare) {
    case CompareOp::Never: return GL_NEVER;
    case CompareOp::Less: return GL_LESS;
    case CompareOp::Equal: return GL_EQUAL;
    case CompareOp::LessEqual: return GL_LEQUAL;
    case CompareOp::Greater: return GL_GREATER;
    case CompareOp::NotEqual: return GL_NOTEQUAL;
    case CompareOp::GreaterEqual: return GL_GEQUAL;
    case CompareOp::Always: return GL_ALWAYS;
    }
    throw std::invalid_argument("Invalid sampler comparison operation");
}

std::array<GLfloat, 4> to_gl(BorderColor color) {
    switch (color) {
    case BorderColor::TransparentBlack: return { 0.0f, 0.0f, 0.0f, 0.0f };
    case BorderColor::OpaqueBlack: return { 0.0f, 0.0f, 0.0f, 1.0f };
    case BorderColor::OpaqueWhite: return { 1.0f, 1.0f, 1.0f, 1.0f };
    }
    throw std::invalid_argument("Invalid sampler border color");
}

bool supports_anisotropy() {
    GLint major = 0;
    GLint minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (major > 4 || (major == 4 && minor >= 6)) return true;

    if (!glGetStringi) return false;
    GLint extension_count = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &extension_count);
    for (GLint index = 0; index < extension_count; ++index) {
        const auto* extension = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(index)));
        if (extension && (std::strcmp(extension, "GL_ARB_texture_filter_anisotropic") == 0
                || std::strcmp(extension, "GL_EXT_texture_filter_anisotropic") == 0)) {
            return true;
        }
    }
    return false;
}

struct NativeSamplerDesc {
    GLint min_filter;
    GLint mag_filter;
    GLint address_u;
    GLint address_v;
    GLint address_w;
    GLint compare;
    std::array<GLfloat, 4> border_color;
    bool anisotropy_supported;
};

NativeSamplerDesc validate(const SamplerDesc& desc) {
    NativeSamplerDesc native{
        .min_filter = to_gl_min_filter(desc.min_filter, desc.mip_filter),
        .mag_filter = to_gl(desc.mag_filter),
        .address_u = to_gl(desc.address_u),
        .address_v = to_gl(desc.address_v),
        .address_w = to_gl(desc.address_w),
        .compare = desc.compare ? to_gl(*desc.compare) : GL_LEQUAL,
        .border_color = to_gl(desc.border_color),
        .anisotropy_supported = false,
    };

    if (!std::isfinite(desc.min_lod) || !std::isfinite(desc.max_lod)
            || desc.min_lod < 0.0f || desc.max_lod < desc.min_lod) {
        throw std::invalid_argument("Sampler LOD range must be finite, non-negative, and ordered");
    }
    if (!std::isfinite(desc.lod_bias)) {
        throw std::invalid_argument("Sampler LOD bias must be finite");
    }
    if (!std::isfinite(desc.max_anisotropy) || desc.max_anisotropy < 1.0f) {
        throw std::invalid_argument("Sampler anisotropy must be finite and at least one");
    }

    GLfloat max_lod_bias = 0.0f;
    glGetFloatv(GL_MAX_TEXTURE_LOD_BIAS, &max_lod_bias);
    if (!std::isfinite(max_lod_bias) || max_lod_bias < 0.0f) {
        throw std::runtime_error("OpenGL returned an invalid sampler LOD bias limit");
    }
    if (std::abs(desc.lod_bias) > max_lod_bias) {
        throw std::invalid_argument("Sampler LOD bias exceeds the OpenGL limit");
    }

    native.anisotropy_supported = supports_anisotropy();
    GLfloat max_anisotropy = 1.0f;
    if (native.anisotropy_supported) {
        glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &max_anisotropy);
        if (!std::isfinite(max_anisotropy) || max_anisotropy < 1.0f) {
            throw std::runtime_error("OpenGL returned an invalid sampler anisotropy limit");
        }
    }
    if (desc.max_anisotropy > max_anisotropy) {
        throw std::invalid_argument("Sampler anisotropy exceeds the OpenGL limit");
    }
    return native;
}

} // namespace

Sampler::Sampler(const rhi::Device& device, const SamplerDesc& desc)
        : Object([](GLuint id) { glDeleteSamplers(1, &id); }), device_(&device), desc_(desc) {
    const NativeSamplerDesc native = validate(desc_);
    glCreateSamplers(1, &id_);
    if (!id_) throw std::runtime_error("OpenGL sampler creation failed");

    glSamplerParameteri(id_, GL_TEXTURE_MIN_FILTER, native.min_filter);
    glSamplerParameteri(id_, GL_TEXTURE_MAG_FILTER, native.mag_filter);
    glSamplerParameteri(id_, GL_TEXTURE_WRAP_S, native.address_u);
    glSamplerParameteri(id_, GL_TEXTURE_WRAP_T, native.address_v);
    glSamplerParameteri(id_, GL_TEXTURE_WRAP_R, native.address_w);
    glSamplerParameterf(id_, GL_TEXTURE_MIN_LOD, desc_.min_lod);
    glSamplerParameterf(id_, GL_TEXTURE_MAX_LOD, desc_.max_lod);
    glSamplerParameterf(id_, GL_TEXTURE_LOD_BIAS, desc_.lod_bias);
    if (native.anisotropy_supported) {
        glSamplerParameterf(id_, GL_TEXTURE_MAX_ANISOTROPY, desc_.max_anisotropy);
    }
    glSamplerParameterfv(id_, GL_TEXTURE_BORDER_COLOR, native.border_color.data());
    glSamplerParameteri(id_, GL_TEXTURE_COMPARE_MODE, desc_.compare ? GL_COMPARE_REF_TO_TEXTURE : GL_NONE);
    glSamplerParameteri(id_, GL_TEXTURE_COMPARE_FUNC, native.compare);
}

const Sampler& require_opengl_sampler(const rhi::Sampler& sampler) {
    const auto* opengl_sampler = dynamic_cast<const Sampler*>(&sampler);
    if (!opengl_sampler) throw std::invalid_argument("Sampler does not use OpenGL");
    return *opengl_sampler;
}

} // namespace vulchovy::rhi::gl
