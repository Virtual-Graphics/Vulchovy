#pragma once

#include "rhi/device.h"

#include <glm/vec4.hpp>
#include <memory>

namespace vulchovy::rhi::gl {

class FrameBuffer;
struct VertexArrayCache;

using ProcAddress = void (*)();
using ProcLoader = ProcAddress (*)(const char*);

// Keep the host's OpenGL 4.6 Core context current while using or destroying the device and its resources.
// The current backend supports one active device per process.
class Device final : public rhi::Device {
public:
    explicit Device(ProcLoader load_proc);
    ~Device() override;

    const DeviceLimits& limits() const override;

    std::unique_ptr<rhi::CommandBuffer> create_command_buffer() override;
    void submit(rhi::CommandBuffer& commands, rhi::Fence* signal) override;

    std::unique_ptr<rhi::Fence> create_fence() override;
    void wait(rhi::Fence& fence) override;

    std::shared_ptr<rhi::GraphicsPipeline> create_graphics_pipeline(const rhi::GraphicsPipelineDesc& desc) override;
    std::shared_ptr<rhi::ComputePipeline> create_compute_pipeline(const rhi::ComputePipelineDesc& desc) override;

    std::shared_ptr<rhi::Buffer> create_buffer(const BufferDesc& desc) override;
    void upload_buffer(rhi::Buffer& buffer, std::span<const std::byte> bytes, std::size_t offset_bytes) override;

    bool supports_image(const ImageDesc& desc) const override;
    std::shared_ptr<rhi::Image> create_image(const ImageDesc& desc) override;
    std::shared_ptr<rhi::ImageView> create_image_view(std::shared_ptr<rhi::Image> image, const ImageViewDesc& desc) override;
    std::shared_ptr<rhi::Sampler> create_sampler(const SamplerDesc& desc) override;

    void upload_image(rhi::Image& image, const ImageUpload& upload) override;
    void generate_mipmaps(rhi::Image& image) override;

    void bind_default_framebuffer(std::uint32_t width, std::uint32_t height);
    void clear_default_framebuffer(const glm::vec4& color);
    void invalidate_pipeline_state();

private:
    DeviceLimits limits_;
    std::unique_ptr<FrameBuffer> framebuffer_;
    std::unique_ptr<VertexArrayCache> vertex_array_cache_;
};

std::unique_ptr<Device> create_device(ProcLoader load_proc);

} // namespace vulchovy::rhi::gl
