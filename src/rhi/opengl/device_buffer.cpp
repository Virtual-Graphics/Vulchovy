#include "rhi/opengl/device_buffer.h"

#include <limits>
#include <stdexcept>

namespace vulchovy::rhi::gl {

DeviceBuffer::DeviceBuffer(const rhi::Device& device, const BufferDesc& desc) : device_(device), desc_(desc) {
    constexpr auto supported_usage = static_cast<std::uint32_t>(
        BufferUsage::Vertex | BufferUsage::Index | BufferUsage::Uniform);
    const auto usage = static_cast<std::uint32_t>(desc.usage);
    if (usage == 0 || (usage & ~supported_usage) != 0 || desc.size_bytes == 0 ||
        desc.size_bytes > static_cast<std::size_t>(std::numeric_limits<GLsizeiptr>::max())) {
        throw std::invalid_argument("Unsupported buffer size or usage");
    }
    if (!valid()) throw std::runtime_error("Could not create OpenGL buffer");

    // Uniform buffers are updated per-frame; allocate with Dynamic hint.
    const auto gl_usage = has_usage(desc.usage, BufferUsage::Uniform)
                              ? gl::Buffer::Usage::Dynamic
                              : gl::Buffer::Usage::Static;
    set_data(nullptr, desc.size_bytes, gl_usage);
    GLint64 allocated_size = 0;
    glGetNamedBufferParameteri64v(id(), GL_BUFFER_SIZE, &allocated_size);
    if (allocated_size != static_cast<GLint64>(desc.size_bytes)) {
        throw std::runtime_error("Could not allocate OpenGL buffer storage");
    }
}

void DeviceBuffer::upload(std::span<const std::byte> bytes, std::size_t offset_bytes) {
    if (offset_bytes > desc_.size_bytes || bytes.size() > desc_.size_bytes - offset_bytes) {
        throw std::invalid_argument("Buffer upload exceeds the allocation");
    }
    if (!bytes.empty()) set_sub_data(static_cast<const void*>(bytes.data()), bytes.size(), offset_bytes);
}

} // namespace vulchovy::rhi::gl
