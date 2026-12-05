#pragma once

#include "rhi/command_buffer.h"
#include "rhi/image.h"
#include "rhi/image_view.h"
#include "rhi/sampler.h"

#include <cstdint>
#include <glm/vec4.hpp>
#include <memory>

namespace vulchovy::rhi {

struct DeviceLimits {
    std::uint32_t max_texture_size = 0;
    std::uint32_t max_render_target_width = 0;
    std::uint32_t max_render_target_height = 0;
};

// A device and its current graphics context outlive all resources and renderers.
class Device {
public:
    virtual ~Device() = default;
    virtual const DeviceLimits& limits() const = 0;
    virtual std::unique_ptr<CommandBuffer> create_command_buffer() = 0;
    // Issues a finished command buffer. Return does not imply GPU completion.
    virtual void submit(CommandBuffer& commands) = 0;

    virtual bool supports_image(const ImageDesc& desc) const = 0;
    virtual std::shared_ptr<Image> create_image(const ImageDesc& desc) = 0;
    virtual std::shared_ptr<ImageView> create_image_view(std::shared_ptr<Image> image, const ImageViewDesc& desc) = 0;
    // Uses the image format and the aspect for this view kind, at mip 0 and layer 0 of a 2D image.
    std::shared_ptr<ImageView> create_default_image_view(std::shared_ptr<Image> image, ImageViewUsage kind);
    virtual std::shared_ptr<Sampler> create_sampler(const SamplerDesc& desc) = 0;

    // Initialization helper for ResourceManager and the default white texture.
    // Can use staging buffers once copy commands are introduced.
    // Source bytes may be released on return; uploads cover a complete 2D color mip/layer.
    virtual void upload_image(Image& image, const ImageUpload& upload) = 0;

    // Makes the host's default framebuffer current at the given size.
    virtual void bind_default_framebuffer(std::uint32_t width, std::uint32_t height) = 0;
    // Clears the host's default framebuffer.
    virtual void clear_default_framebuffer(const glm::vec4& color) = 0;
    // Drops cached pipeline state after the host has changed backend state directly.
    virtual void invalidate_pipeline_state() = 0;
};

} // namespace vulchovy::rhi
