#include "rhi/opengl/device.h"

#include "rhi/opengl/command.h"
#include "rhi/opengl/debug.h"
#include "rhi/opengl/gl_render_target.h"
#include "rhi/log.h"
#include "rhi/opengl/pipeline_state.h"
#include "render/opengl/renderer.h"

#include <algorithm>
#include <atomic>
#include <stdexcept>
#include <utility>

namespace vulchovy::rhi::opengl {
namespace {

std::atomic_bool device_active = false;
thread_local ProcLoader loading_proc = nullptr;

class OpenGLDevice final : public Device {
public:
    OpenGLDevice(ProcLoader load_proc, DeviceOptions options) : log_(std::move(options.log)) {
        detail::LogScope scope(&log_);
        loading_proc = load_proc;
        const auto loaded = gladLoadGLLoader([](const char* name) {
            return reinterpret_cast<void*>(loading_proc(name));
        });
        loading_proc = nullptr;
        GLint profile = 0;
        if (loaded && GLAD_GL_VERSION_4_6) glGetIntegerv(GL_CONTEXT_PROFILE_MASK, &profile);
        if (!loaded || !GLAD_GL_VERSION_4_6 || !(profile & GL_CONTEXT_CORE_PROFILE_BIT)) {
            detail::log(LogLevel::Error, "Vulchovy requires a current OpenGL 4.6 Core context");
            throw std::runtime_error("Vulchovy requires a current OpenGL 4.6 Core context");
        }

        PipelineState::reset_cache();
        GLint texture_size = 0;
        GLint framebuffer_width = 0;
        GLint framebuffer_height = 0;
        GLint viewport_size[2]{};
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &texture_size);
        glGetIntegerv(GL_MAX_FRAMEBUFFER_WIDTH, &framebuffer_width);
        glGetIntegerv(GL_MAX_FRAMEBUFFER_HEIGHT, &framebuffer_height);
        glGetIntegerv(GL_MAX_VIEWPORT_DIMS, viewport_size);
        limits_ = {
            .max_texture_size = static_cast<std::uint32_t>(texture_size),
            .max_render_target_width = static_cast<std::uint32_t>(std::min({ texture_size, framebuffer_width, viewport_size[0] })),
            .max_render_target_height = static_cast<std::uint32_t>(std::min({ texture_size, framebuffer_height, viewport_size[1] })),
        };
        if (log_) init_debug_output(log_);
        detail::log(LogLevel::Info, "OpenGL device initialized: {} ({} / {})",
                reinterpret_cast<const char*>(glGetString(GL_VERSION)),
                reinterpret_cast<const char*>(glGetString(GL_VENDOR)),
                reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
    }

    ~OpenGLDevice() override {
        if (log_) glDebugMessageCallback(nullptr, nullptr);
        device_active = false;
    }

    const DeviceLimits& limits() const override { return limits_; }

    std::unique_ptr<RenderTarget> create_render_target(const RenderTarget::Spec& spec) override {
        return std::make_unique<OpenGLRenderTarget>(
                OpenGLRenderTarget::Spec{ .width = spec.width, .height = spec.height }, this, &log_);
    }

    void bind_default_framebuffer(std::uint32_t width, std::uint32_t height) override {
        OpenGLRenderTarget::unbind();
        Command::set_viewport(width, height);
    }

    void clear_default_framebuffer(const glm::vec4& color) override {
        OpenGLRenderTarget::unbind();
        Command::clear(color);
    }

    void invalidate_pipeline_state() override { PipelineState::reset_cache(); }

private:
    std::unique_ptr<render::detail::RendererBackend> create_renderer() override {
        return render::detail::create_opengl_renderer(*this, log_);
    }

    LogSink log_;
    DeviceLimits limits_;
};

} // namespace

std::unique_ptr<Device> create_device(ProcLoader load_proc, DeviceOptions options) {
    if (!load_proc) throw std::invalid_argument("An OpenGL function loader is required");
    if (device_active.exchange(true)) throw std::logic_error("Only one OpenGL device may be active");
    try {
        return std::make_unique<OpenGLDevice>(load_proc, std::move(options));
    } catch (...) {
        loading_proc = nullptr;
        device_active = false;
        throw;
    }
}

} // namespace vulchovy::rhi::opengl
