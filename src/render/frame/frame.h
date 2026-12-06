#pragma once

#include "render/frame/uniform_arena.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace vulchovy::rhi {
class CommandBuffer;
class Device;
class Fence;
} // namespace vulchovy::rhi

namespace vulchovy::render {

class Frame {
public:
    explicit Frame(rhi::Device& device);
    Frame(Frame&&) noexcept;
    ~Frame();

    std::uint64_t       index() const noexcept { return index_; }
    rhi::CommandBuffer& commands() noexcept { return *commands_; }

    // 拷贝到 uniform 内存中，该内存在 GPU 完成本帧之前一直有效。
    UniformAllocation allocate_uniform(std::span<const std::byte> bytes) { return uniforms_.allocate(bytes); }
    // 让资源保持存活，直到 GPU 完成截至本帧提交的所有工作。
    void defer_release(std::shared_ptr<const void> resource);

private:
    friend class FrameManager;

    std::unique_ptr<rhi::Fence>              fence_;
    std::unique_ptr<rhi::CommandBuffer>      commands_;
    UniformArena                             uniforms_;
    std::vector<std::shared_ptr<const void>> releases_;
    std::uint64_t                            index_ = 0;
};

} // namespace vulchovy::render
