#pragma once

#include "rhi/command_buffer.h"
#include "rhi/fence.h"
#include "rhi/image.h"
#include "rhi/image_view.h"
#include "rhi/pipeline.h"
#include "rhi/sampler.h"

#include <cstdint>
#include <memory>
#include <span>

namespace vulchovy::rhi {

struct DeviceLimits {
    std::uint32_t max_texture_size = 0;
    std::uint32_t max_render_target_width = 0;
    std::uint32_t max_render_target_height = 0;
    std::uint32_t max_vertex_bindings = 0;
    std::uint32_t max_vertex_attributes = 0;
    std::uint32_t max_vertex_stride = 0;
    std::uint32_t max_vertex_attribute_offset = 0;
    // Uniform buffer 绑定的 offset 必须是该值（2 的幂）的整数倍。
    std::uint32_t uniform_buffer_offset_alignment = 0;
    float max_sampler_anisotropy = 1.0f;
    std::uint32_t max_array_texture_layers = 256;
};

// A device and its current graphics context outlive all resources and renderers.
class Device {
public:
    virtual ~Device() = default;
    virtual const DeviceLimits& limits() const = 0;
    virtual std::unique_ptr<CommandBuffer> create_command_buffer() = 0;
    // Issues a finished command buffer. Return does not imply GPU completion.
    // 非空的 fence 会进入 pending 状态，GPU 完成这批工作后被 signal；
    // 传入时它不能已处于 pending 状态。
    virtual void submit(CommandBuffer& commands, Fence* signal = nullptr) = 0;

    virtual std::unique_ptr<Fence> create_fence() = 0;
    // 阻塞直到 fence 被 signal，然后将其恢复为非 pending 状态。
    virtual void wait(Fence& fence) = 0;

    virtual std::shared_ptr<GraphicsPipeline> create_graphics_pipeline(const GraphicsPipelineDesc& desc) = 0;
    virtual std::shared_ptr<ComputePipeline> create_compute_pipeline(const ComputePipelineDesc& desc) = 0;

    virtual std::shared_ptr<Buffer> create_buffer(const BufferDesc& desc) = 0;
    // Copies initialization data. A subsequent ordered submit can read it.
    // Source bytes may be released when this call returns.
    virtual void upload_buffer(Buffer& buffer, std::span<const std::byte> bytes, std::size_t offset_bytes = 0) = 0;

    virtual bool supports_image(const ImageDesc& desc) const = 0;
    virtual std::shared_ptr<Image> create_image(const ImageDesc& desc) = 0;
    virtual std::shared_ptr<ImageView> create_image_view(std::shared_ptr<Image> image, const ImageViewDesc& desc) = 0;
    // Uses the image format and the aspect for this view kind, at mip 0 and layer 0 of a 2D image.
    std::shared_ptr<ImageView> create_default_image_view(std::shared_ptr<Image> image, ImageViewUsage kind);
    virtual std::shared_ptr<Sampler> create_sampler(const SamplerDesc& desc) = 0;

    // Initialization helper. Source bytes may be released on return; uploads cover a complete 2D color mip/layer.
    virtual void upload_image(Image& image, const ImageUpload& upload) = 0;
    // Generates mip levels 1..N-1 from mip 0 for a color image created with mip_levels > 1.
    virtual void generate_mipmaps(Image& image) = 0;
};

} // namespace vulchovy::rhi
