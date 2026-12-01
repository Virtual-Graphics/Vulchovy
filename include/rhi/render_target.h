#pragma once

#include <cstdint>
#include <glm/vec4.hpp>

namespace vulchovy::rhi {

class RenderTarget {
public:
    struct Spec {
        std::uint32_t width = 1;
        std::uint32_t height = 1;
    };

    virtual ~RenderTarget() = default;
    virtual void resize(std::uint32_t width, std::uint32_t height) = 0;
    virtual std::uint32_t width() const = 0;
    virtual std::uint32_t height() const = 0;

    // Makes this target current for subsequent draws.
    virtual void bind() const = 0;
    // Clears the target's color and depth attachments.
    virtual void clear(const glm::vec4& color, float depth = 1.0f) const = 0;
    // Backend texture name of the color attachment, for host interop (for example ImGui).
    // The name is borrowed and stays valid until the target is resized or destroyed.
    virtual std::uint32_t color_texture_name() const = 0;
};

} // namespace vulchovy::rhi
