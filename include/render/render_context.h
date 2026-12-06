#pragma once

#include "rhi/command_buffer.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <type_traits>

namespace vulchovy::rhi {
class Buffer;
class Device;
} // namespace vulchovy::rhi

namespace vulchovy::render {

class Frame;

// Per-frame uniform memory slice; valid until the owning frame's uniform arena is reset.
struct UniformAllocation {
    rhi::Buffer* buffer = nullptr;
    std::size_t  offset = 0;
    std::size_t  size   = 0;
};

// Per-frame recording context passed to Frame Graph pass execute callbacks.
// Exposes command recording, per-frame uniform allocation, and deferred GPU resource release
// without leaking internal FrameManager / UniformArena types.
class RenderContext {
public:
    // Standalone constructor (e.g. for custom graphs or unit tests without a FrameManager).
    RenderContext(rhi::Device& device, rhi::CommandBuffer& commands) noexcept;
    // Frame-backed constructor used by Renderer during an active frame.
    RenderContext(rhi::Device& device, Frame& frame) noexcept;

    rhi::Device&        device() noexcept { return device_; }
    rhi::CommandBuffer& commands() noexcept { return commands_; }

    UniformAllocation allocate_uniform(std::span<const std::byte> bytes);

    template <typename T>
    UniformAllocation allocate_uniform(const T& value) {
        static_assert(std::is_trivially_copyable_v<T>, "Uniform data must be trivially copyable");
        return allocate_uniform(std::as_bytes(std::span{ &value, 1 }));
    }

    void bind_uniform(std::uint32_t binding, const UniformAllocation& allocation);

    template <typename T>
    void push_uniform(std::uint32_t binding, const T& value) {
        bind_uniform(binding, allocate_uniform(value));
    }

    void defer_release(std::shared_ptr<const void> resource);

private:
    rhi::Device&        device_;
    rhi::CommandBuffer& commands_;
    Frame*              frame_ = nullptr;
};

} // namespace vulchovy::render
