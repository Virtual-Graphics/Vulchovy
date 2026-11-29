#pragma once

#include <cstdint>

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
};

} // namespace vulchovy::rhi
