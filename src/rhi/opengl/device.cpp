#include "rhi/opengl/device.h"

#include "rhi/log.h"
#include "rhi/opengl/command_buffer.h"
#include "rhi/opengl/debug.h"
#include "rhi/opengl/device_buffer.h"
#include "rhi/opengl/fence.h"
#include "rhi/opengl/frame_buffer.h"
#include "rhi/opengl/image.h"
#include "rhi/opengl/image_view.h"
#include "rhi/opengl/pipeline.h"
#include "rhi/opengl/pipeline_state.h"
#include "rhi/opengl/sampler.h"

#include <algorithm>
#include <atomic>
#include <stdexcept>
#include <utility>

namespace vulchovy::rhi::gl {
namespace {

std::atomic_bool device_active = false;
thread_local ProcLoader loading_proc = nullptr;

} // namespace

Device::Device(ProcLoader load_proc) {
    loading_proc = load_proc;
    const auto loaded = gladLoadGLLoader([](const char* name) {
        return reinterpret_cast<void*>(loading_proc(name));
    });
    loading_proc = nullptr;
    GLint profile = 0;
    if (loaded && GLAD_GL_VERSION_4_6) glGetIntegerv(GL_CONTEXT_PROFILE_MASK, &profile);
    if (!loaded || !GLAD_GL_VERSION_4_6 || !(profile & GL_CONTEXT_CORE_PROFILE_BIT)) {
        rhi::log::error("Vulchovy requires a current OpenGL 4.6 Core context");
        throw std::runtime_error("Vulchovy requires a current OpenGL 4.6 Core context");
    }

    PipelineState::reset_cache();
    glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
    GLint texture_size = 0;
    GLint framebuffer_width = 0;
    GLint framebuffer_height = 0;
    GLint viewport_size[2]{};
    GLint vertex_bindings = 0;
    GLint vertex_attributes = 0;
    GLint vertex_stride = 0;
    GLint vertex_attribute_offset = 0;
    GLint uniform_offset_alignment = 0;
    GLfloat max_anisotropy = 1.0f;
    GLint max_array_layers = 256;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &texture_size);
    glGetIntegerv(GL_MAX_FRAMEBUFFER_WIDTH, &framebuffer_width);
    glGetIntegerv(GL_MAX_FRAMEBUFFER_HEIGHT, &framebuffer_height);
    glGetIntegerv(GL_MAX_VIEWPORT_DIMS, viewport_size);
    glGetIntegerv(GL_MAX_VERTEX_ATTRIB_BINDINGS, &vertex_bindings);
    glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &vertex_attributes);
    glGetIntegerv(GL_MAX_VERTEX_ATTRIB_STRIDE, &vertex_stride);
    glGetIntegerv(GL_MAX_VERTEX_ATTRIB_RELATIVE_OFFSET, &vertex_attribute_offset);
    glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &uniform_offset_alignment);
    glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &max_anisotropy);
    glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS, &max_array_layers);
    limits_ = {
        .max_texture_size = static_cast<std::uint32_t>(texture_size),
        .max_render_target_width = static_cast<std::uint32_t>(std::min({ texture_size, framebuffer_width, viewport_size[0] })),
        .max_render_target_height = static_cast<std::uint32_t>(std::min({ texture_size, framebuffer_height, viewport_size[1] })),
        .max_vertex_bindings = static_cast<std::uint32_t>(vertex_bindings),
        .max_vertex_attributes = static_cast<std::uint32_t>(vertex_attributes),
        .max_vertex_stride = static_cast<std::uint32_t>(vertex_stride),
        .max_vertex_attribute_offset = static_cast<std::uint32_t>(vertex_attribute_offset),
        .uniform_buffer_offset_alignment = static_cast<std::uint32_t>(std::max(uniform_offset_alignment, 1)),
        .max_sampler_anisotropy = std::max(max_anisotropy, 1.0f),
        .max_array_texture_layers = static_cast<std::uint32_t>(std::max(max_array_layers, 1)),
    };
    if (rhi::log::has_logger()) init_debug_output();
    rhi::log::info("OpenGL device initialized: {} ({} / {})",
            reinterpret_cast<const char*>(glGetString(GL_VERSION)),
            reinterpret_cast<const char*>(glGetString(GL_VENDOR)),
            reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
}

Device::~Device() {
    glDebugMessageCallback(nullptr, nullptr);
    device_active = false;
}

const DeviceLimits& Device::limits() const { return limits_; }

std::unique_ptr<rhi::CommandBuffer> Device::create_command_buffer() {
    return std::make_unique<CommandBuffer>(*this);
}

void Device::submit(rhi::CommandBuffer& commands, rhi::Fence* signal) {
    auto& native = require_opengl_command_buffer(commands);
    if (&native.device() != this) {
        throw std::invalid_argument("Command buffer belongs to another device");
    }
    Fence* fence = signal ? &require_opengl_fence(*this, *signal) : nullptr;
    if (fence && fence->pending()) throw std::logic_error("Fence is already pending");
    if (!framebuffer_) {
        framebuffer_ = std::make_unique<FrameBuffer>();
    }
    if (!vertex_array_cache_) {
        vertex_array_cache_ = std::make_unique<VertexArrayCache>();
    }
    native.replay(*framebuffer_, *vertex_array_cache_);
    if (fence) fence->signal();
}

std::unique_ptr<rhi::Fence> Device::create_fence() {
    return std::make_unique<Fence>(*this);
}

void Device::wait(rhi::Fence& fence) {
    require_opengl_fence(*this, fence).wait();
}

std::shared_ptr<rhi::GraphicsPipeline> Device::create_graphics_pipeline(const rhi::GraphicsPipelineDesc& desc) {
    return std::make_shared<GraphicsPipeline>(*this, desc);
}

std::shared_ptr<rhi::ComputePipeline> Device::create_compute_pipeline(const rhi::ComputePipelineDesc& desc) {
    return std::make_shared<ComputePipeline>(*this, desc);
}

std::shared_ptr<rhi::Buffer> Device::create_buffer(const BufferDesc& desc) {
    return std::make_shared<DeviceBuffer>(*this, desc);
}
void Device::upload_buffer(rhi::Buffer& buffer, std::span<const std::byte> bytes, std::size_t offset_bytes) {
    auto* native = dynamic_cast<DeviceBuffer*>(&buffer);
    if (!native || &native->device() != this) {
        throw std::invalid_argument("Buffer belongs to another backend or device");
    }
    native->upload(bytes, offset_bytes);
}

bool Device::supports_image(const ImageDesc& desc) const {
    return supports_image_desc(desc, limits_);
}

std::shared_ptr<rhi::Image> Device::create_image(const ImageDesc& desc) {
    return std::make_shared<Image>(*this, desc);
}

std::shared_ptr<rhi::ImageView> Device::create_image_view(std::shared_ptr<rhi::Image> image, const ImageViewDesc& desc) {
    auto native_image = std::dynamic_pointer_cast<Image>(image);
    if (!native_image || &native_image->device() != this) {
        throw std::invalid_argument("Image belongs to another backend or device");
    }
    return std::make_shared<ImageView>(std::move(native_image), desc);
}

std::shared_ptr<rhi::Sampler> Device::create_sampler(const SamplerDesc& desc) {
    return std::make_shared<Sampler>(*this, desc);
}

void Device::upload_image(rhi::Image& image, const ImageUpload& upload) {
    const auto& native_image = require_opengl_image(image);
    if (&native_image.device() != this)
        throw std::invalid_argument("Image belongs to another device");
    upload_image_data(native_image, upload);
}

void Device::generate_mipmaps(rhi::Image& image) {
    const auto& native_image = require_opengl_image(image);
    if (&native_image.device() != this)
        throw std::invalid_argument("Image belongs to another device");
    const auto& desc = native_image.desc();
    if (is_depth_format(desc.format) || is_compressed_format(desc.format) || !has_usage(desc.usage, ImageUsage::Sampled) ||
        !has_usage(desc.usage, ImageUsage::TransferDestination)) {
        throw std::invalid_argument("Mipmap generation requires an uncompressed sampled color transfer-destination image");
    }
    if (desc.mip_levels > 1) {
        glGenerateTextureMipmap(native_image.native_texture());
    }
}

void Device::bind_default_framebuffer(std::uint32_t width, std::uint32_t height) {
    FrameBuffer::unbind();
    glViewport(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height));
}

void Device::clear_default_framebuffer(const glm::vec4& color) {
    FrameBuffer::unbind();
    glClearColor(color.r, color.g, color.b, color.a);
    glClearDepth(1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void Device::invalidate_pipeline_state() { PipelineState::reset_cache(); }

std::unique_ptr<Device> create_device(ProcLoader load_proc) {
    if (!load_proc) throw std::invalid_argument("An OpenGL function loader is required");
    if (device_active.exchange(true)) throw std::logic_error("Only one OpenGL device may be active");
    try {
        return std::make_unique<Device>(load_proc);
    } catch (...) {
        loading_proc = nullptr;
        device_active = false;
        throw;
    }
}

} // namespace vulchovy::rhi::gl
