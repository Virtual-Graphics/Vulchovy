#include "rhi/opengl/fence.h"

#include <stdexcept>

namespace vulchovy::rhi::gl {

Fence::~Fence() {
    if (sync_) glDeleteSync(sync_);
}

void Fence::signal() {
    if (sync_) throw std::logic_error("Fence is already pending");
    sync_ = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    if (!sync_) throw std::runtime_error("Could not create OpenGL sync object");
}

void Fence::wait() {
    if (!sync_) return;
    constexpr GLuint64 timeout_ns = 100'000'000;
    // 第一次等待时 flush，确保 sync 命令一定会送达 GPU。
    GLbitfield flags = GL_SYNC_FLUSH_COMMANDS_BIT;
    for (;;) {
        const GLenum result = glClientWaitSync(sync_, flags, timeout_ns);
        if (result == GL_ALREADY_SIGNALED || result == GL_CONDITION_SATISFIED) break;
        if (result == GL_WAIT_FAILED) throw std::runtime_error("OpenGL fence wait failed");
        flags = 0;
    }
    glDeleteSync(sync_);
    sync_ = nullptr;
}

Fence& require_opengl_fence(const rhi::Device& device, rhi::Fence& fence) {
    auto* native = dynamic_cast<Fence*>(&fence);
    if (!native || &native->device() != &device) {
        throw std::invalid_argument("Fence belongs to another backend or device");
    }
    return *native;
}

} // namespace vulchovy::rhi::gl
