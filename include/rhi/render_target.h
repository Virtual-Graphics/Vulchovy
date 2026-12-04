#pragma once

#include "rhi/image_view.h"

#include <cstdint>
#include <glm/vec4.hpp>
#include <memory>
#include <optional>

namespace vulchovy::rhi {

class RenderTarget {
public:
    struct Spec {
        std::uint32_t width = 1;
        std::uint32_t height = 1;
        std::optional<ImageFormat> color_format = ImageFormat::RGBA8UNorm;
        std::optional<ImageFormat> depth_format = ImageFormat::D24UNormS8UInt;
        std::string debug_name;
    };

    virtual ~RenderTarget() = default;
    // Recreates immutable images/views; retained views continue to own the old images.
    virtual void resize(std::uint32_t width, std::uint32_t height) = 0;
    virtual std::uint32_t width() const = 0;
    virtual std::uint32_t height() const = 0;
    virtual const Device& device() const noexcept = 0;

    virtual std::shared_ptr<ImageView> color_view() const = 0;
    virtual std::shared_ptr<ImageView> depth_view() const = 0;
    virtual std::shared_ptr<ImageView> color_attachment() const = 0;
    virtual std::shared_ptr<ImageView> depth_attachment() const = 0;

    // Makes this target current for subsequent draws.
    virtual void bind() const = 0;
    // Clears the target's color and depth attachments.
    virtual void clear(const glm::vec4& color, float depth = 1.0f) const = 0;
};

} // namespace vulchovy::rhi
