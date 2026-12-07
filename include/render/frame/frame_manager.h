#pragma once

#include "render/frame/frame.h"

#include <cstdint>
#include <vector>

namespace vulchovy::rhi { class Device; }

namespace vulchovy::render {

// 帧节奏管理：在 frames in flight 个 slot 之间轮转。begin_frame() 等待 GPU 完成上一次使用
// 该 slot 的帧，然后回收其 uniform 内存和延迟释放的资源。单线程使用；device 的生命周期必须长于它。
class FrameManager {
public:
    static constexpr std::uint32_t kDefaultFramesInFlight = 2;

    explicit FrameManager(rhi::Device& device, std::uint32_t frames_in_flight = kDefaultFramesInFlight);
    ~FrameManager();
    FrameManager(const FrameManager&) = delete;
    FrameManager& operator=(const FrameManager&) = delete;

    Frame& begin_frame();
    void end_frame();
    void abort_frame();
    void wait_idle();

    bool   in_frame() const noexcept { return in_frame_; }
    Frame& current_frame();

    std::uint64_t frame_index() const noexcept { return frame_index_; }
    std::uint32_t frames_in_flight() const noexcept { return static_cast<std::uint32_t>(frames_.size()); }

private:
    // 用一次空提交 signal 该 slot 的 fence，使其延迟释放排在之前的 GPU 工作之后。
    void retire_unsubmitted(Frame& frame);

    rhi::Device&       device_;
    std::vector<Frame> frames_;
    std::uint64_t      frame_index_ = 0;
    bool               in_frame_    = false;
};

} // namespace vulchovy::render
