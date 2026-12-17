#include "render/frame/frame_manager.h"

#include "rhi/device.h"
#include "rhi/log.h"

#include <stdexcept>
#include <utility>

namespace vulchovy::render {

Frame::Frame(rhi::Device& device) : fence_(device.create_fence()), uniforms_(device) {}
Frame::Frame(Frame&&) noexcept = default;
Frame::~Frame() = default;

void Frame::defer_release(std::shared_ptr<const void> resource) {
    if (resource) releases_.push_back(std::move(resource));
}

FrameManager::FrameManager(rhi::Device& device, std::uint32_t frames_in_flight) : device_(device) {
    if (frames_in_flight == 0) throw std::invalid_argument("At least one frame in flight is required");
    frames_.reserve(frames_in_flight);
    for (std::uint32_t i = 0; i < frames_in_flight; ++i) frames_.emplace_back(device);
}

FrameManager::~FrameManager() {
    // uniform 块和延迟释放的资源可能仍在被 in-flight 的帧读取。
    for (auto& frame : frames_) {
        try {
            device_.wait(*frame.fence_);
        } catch (const std::exception& error) {
            rhi::log::error("FrameManager: fence wait failed during shutdown: {}", error.what());
        }
    }
}

Frame& FrameManager::begin_frame() {
    if (in_frame_) throw std::logic_error("A frame is already being recorded");
    auto& frame = frames_[frame_index_ % frames_.size()];
    device_.wait(*frame.fence_);
    frame.releases_.clear();
    frame.uniforms_.reset();
    if (!frame.commands_) {
        frame.commands_ = device_.create_command_buffer();
    } else {
        frame.commands_->reset();
    }
    frame.commands_->begin();
    frame.index_ = frame_index_;
    in_frame_    = true;
    return frame;
}

void FrameManager::end_frame() {
    auto& frame = current_frame();
    in_frame_ = false;
    try {
        frame.commands_->end();
        device_.submit(*frame.commands_, frame.fence_.get());
    } catch (...) {
        retire_unsubmitted(frame);
        throw;
    }
    ++frame_index_;
}

void FrameManager::abort_frame() {
    auto& frame = current_frame();
    in_frame_ = false;
    retire_unsubmitted(frame);
}

void FrameManager::wait_idle() {
    if (in_frame_) throw std::logic_error("Cannot wait_idle() while recording a frame");
    for (auto& frame : frames_) {
        device_.wait(*frame.fence_);
    }
}

Frame& FrameManager::current_frame() {
    if (!in_frame_) throw std::logic_error("No frame is being recorded");
    return frames_[frame_index_ % frames_.size()];
}

void FrameManager::retire_unsubmitted(Frame& frame) {
    if (!frame.commands_) {
        frame.commands_ = device_.create_command_buffer();
    } else {
        frame.commands_->reset();
    }
    frame.commands_->begin();
    frame.commands_->end();
    device_.submit(*frame.commands_, frame.fence_.get());
    ++frame_index_;
}

} // namespace vulchovy::render
