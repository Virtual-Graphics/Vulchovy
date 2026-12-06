#pragma once

namespace vulchovy::rhi {

class Device;

// 已提交工作的完成标记，可在 CPU 端等待。fence 从携带它的 submit 开始进入 pending，
// 直到某次 wait 返回为止；等待非 pending 的 fence 会立即返回。
// device 的生命周期必须长于 fence。
class Fence {
public:
    virtual ~Fence() = default;
    Fence(const Fence&) = delete;
    Fence& operator=(const Fence&) = delete;

    virtual const Device& device() const noexcept = 0;

protected:
    Fence() = default;
};

} // namespace vulchovy::rhi
