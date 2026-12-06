#pragma once

#include "rhi/fence.h"

#include <glad/glad.h>

namespace vulchovy::rhi::gl {

class Fence final : public rhi::Fence {
public:
    explicit Fence(const rhi::Device& device) : device_(device) {}
    ~Fence() override;

    const rhi::Device& device() const noexcept override { return device_; }
    bool pending() const noexcept { return sync_ != nullptr; }
    // 在目前已发出的命令之后插入一个 sync 对象。
    void signal();
    void wait();

private:
    const rhi::Device& device_;
    GLsync sync_ = nullptr;
};

Fence& require_opengl_fence(const rhi::Device& device, rhi::Fence& fence);

} // namespace vulchovy::rhi::gl
