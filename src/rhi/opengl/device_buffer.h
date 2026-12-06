#pragma once

#include "rhi/buffer.h"
#include "rhi/opengl/buffer.h"

#include <span>

namespace vulchovy::rhi::gl {

class DeviceBuffer final : public rhi::Buffer, private gl::Buffer {
public:
    DeviceBuffer(const rhi::Device& device, const BufferDesc& desc);

    const BufferDesc& desc() const noexcept override { return desc_; }
    const rhi::Device& device() const noexcept override { return device_; }
    std::span<std::byte> mapped() noexcept override { return mapped_; }
    GLuint native_buffer() const noexcept { return id(); }
    void upload(std::span<const std::byte> bytes, std::size_t offset_bytes);

private:
    const rhi::Device& device_;
    BufferDesc desc_;
    std::span<std::byte> mapped_;
};

} // namespace vulchovy::rhi::gl
