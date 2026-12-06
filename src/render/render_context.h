#pragma once

#include "render/frame/frame.h"
#include "rhi/command_buffer.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
#include <type_traits>

namespace vulchovy::rhi { class Device; }

namespace vulchovy::render {

// 录制视图：Pass 通过它向当前帧录制命令、分配帧内 uniform。不拥有任何资源，
// 帧的生命周期由 FrameManager 管理。
class RenderContext {
public:
    RenderContext(rhi::Device& device, Frame& frame) noexcept : device_(device), frame_(frame) {}

    rhi::Device&        device() noexcept { return device_; }
    Frame&              frame() noexcept { return frame_; }
    rhi::CommandBuffer& commands() noexcept { return frame_.commands(); }

    UniformAllocation allocate_uniform(std::span<const std::byte> bytes) { return frame_.allocate_uniform(bytes); }
    template<class T>
    UniformAllocation allocate_uniform(const T& value) {
        static_assert(std::is_trivially_copyable_v<T>, "Uniform data must be trivially copyable");
        return allocate_uniform(std::as_bytes(std::span{ &value, 1 }));
    }
    void bind_uniform(std::uint32_t binding, const UniformAllocation& allocation) {
        if (!allocation.buffer) throw std::invalid_argument("Uniform allocation is empty");
        commands().bind_uniform_buffer(binding, *allocation.buffer, allocation.offset, allocation.size);
    }
    template<class T>
    void push_uniform(std::uint32_t binding, const T& value) { bind_uniform(binding, allocate_uniform(value)); }

    void defer_release(std::shared_ptr<const void> resource) { frame_.defer_release(std::move(resource)); }

private:
    rhi::Device& device_;
    Frame&       frame_;
};

} // namespace vulchovy::render
