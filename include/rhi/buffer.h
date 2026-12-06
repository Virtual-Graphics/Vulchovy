#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace vulchovy::rhi {

class Device;

enum class BufferUsage : std::uint32_t {
    None        = 0,
    Vertex      = 1u << 0,
    Index       = 1u << 1,
    Uniform     = 1u << 2,
    Storage     = 1u << 3,
    Indirect    = 1u << 4,
    TransferSrc = 1u << 5,
    TransferDst = 1u << 6,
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

enum class BufferMemory {
    DeviceLocal,  // 通过 Device::upload_buffer 或 CommandBuffer::update_buffer 写入
    HostVisible,  // 持久映射且 coherent；通过 Buffer::mapped() 写入
};

struct BufferDesc {
    std::size_t size_bytes = 0;
    BufferUsage usage = BufferUsage::Vertex;
    BufferMemory memory = BufferMemory::DeviceLocal;

    bool operator==(const BufferDesc&) const = default;
};

// The device must outlive the buffer.
class Buffer {
public:
    virtual ~Buffer() = default;
    virtual const BufferDesc& desc() const noexcept = 0;
    virtual const Device& device() const noexcept = 0;
    // HostVisible 内存返回整个 buffer 的映射，其他情况返回空。写入对之后提交的工作可见；
    // 调用方不得写入仍被未完成工作读取的范围。
    virtual std::span<std::byte> mapped() noexcept = 0;
};

} // namespace vulchovy::rhi
