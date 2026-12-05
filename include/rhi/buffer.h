#pragma once

#include <cstddef>
#include <cstdint>

namespace vulchovy::rhi {

class Device;

enum class BufferUsage : std::uint32_t {
    Vertex  = 1u << 0,
    Index   = 1u << 1,
    Uniform = 1u << 2,
};

constexpr BufferUsage operator|(BufferUsage lhs, BufferUsage rhs) noexcept {
    return static_cast<BufferUsage>(static_cast<std::uint32_t>(lhs) | static_cast<std::uint32_t>(rhs));
}

constexpr bool has_usage(BufferUsage usage, BufferUsage required) noexcept {
    const auto bits = static_cast<std::uint32_t>(usage);
    const auto mask = static_cast<std::uint32_t>(required);
    return (bits & mask) == mask;
}

enum class IndexType { Uint16, Uint32 };

struct BufferDesc {
    std::size_t size_bytes = 0;
    BufferUsage usage = BufferUsage::Vertex;
};

// The device must outlive the buffer.
class Buffer {
public:
    virtual ~Buffer() = default;
    virtual const BufferDesc& desc() const noexcept = 0;
    virtual const Device& device() const noexcept = 0;
};

} // namespace vulchovy::rhi
