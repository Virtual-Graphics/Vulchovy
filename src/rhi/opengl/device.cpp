#include "rhi/opengl/device.h"

#include "rhi/log.h"
#include "rhi/opengl/command.h"
#include "rhi/opengl/debug.h"
#include "rhi/opengl/image.h"
#include "rhi/opengl/image_view.h"
#include "rhi/opengl/render_target.h"
#include "rhi/opengl/pipeline_state.h"
#include "rhi/opengl/sampler.h"

#include <algorithm>
#include <atomic>
#include <stdexcept>
#include <utility>

namespace vulchovy::rhi::gl {
namespace {

std::atomic_bool device_active = false;
thread_local ProcLoader loading_proc = nullptr;

class OpenGLDevice final : public Device {
public:
    explicit OpenGLDevice(ProcLoader load_proc) {
        loading_proc = load_proc;
        const auto loaded = gladLoadGLLoader([](const char* name) {
            return reinterpret_cast<void*>(loading_proc(name));
        });
        loading_proc = nullptr;
        GLint profile = 0;
        if (loaded && GLAD_GL_VERSION_4_6) glGetIntegerv(GL_CONTEXT_PROFILE_MASK, &profile);
        if (!loaded || !GLAD_GL_VERSION_4_6 || !(profile & GL_CONTEXT_CORE_PROFILE_BIT)) {
            rhi::log::error("Vulchovy requires a current OpenGL 4.6 Core context");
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
        if (rhi::log::has_logger()) init_debug_output();
        rhi::log::info("OpenGL device initialized: {} ({} / {})",
                reinterpret_cast<const char*>(glGetString(GL_VERSION)),
                reinterpret_cast<const char*>(glGetString(GL_VENDOR)),
                reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
    }

    ~OpenGLDevice() override {
        glDebugMessageCallback(nullptr, nullptr);
        device_active = false;
    }

    const DeviceLimits& limits() const override { return limits_; }

    std::unique_ptr<rhi::RenderTarget> create_render_target(const rhi::RenderTarget::Spec& spec) override {
        return std::make_unique<RenderTarget>(*this, spec);
    }

    bool supports_image(const ImageDesc& desc) const override {
        return supports_image_desc(desc, limits_);
    }

    std::shared_ptr<rhi::Image> create_image(const ImageDesc& desc) override {
        return std::make_shared<Image>(*this, desc);
    }

    std::shared_ptr<rhi::ImageView> create_image_view(std::shared_ptr<rhi::Image> image, const ImageViewDesc& desc) override {
        auto native_image = std::dynamic_pointer_cast<Image>(image);
        if (!native_image || &native_image->device() != this) {
            throw std::invalid_argument("Image belongs to another backend or device");
        }
        return std::make_shared<ImageView>(std::move(native_image), desc);
    }

    std::shared_ptr<rhi::Sampler> create_sampler(const SamplerDesc& desc) override {
        return std::make_shared<Sampler>(*this, desc);
    }

    void upload_image(rhi::Image& image, const ImageUpload& upload) override {
        const auto& native_image = require_opengl_image(image);
        if (&native_image.device() != this)
            throw std::invalid_argument("Image belongs to another device");
        upload_image_data(native_image, upload);
    }

    void bind_default_framebuffer(std::uint32_t width, std::uint32_t height) override {
        RenderTarget::unbind();
        Command::set_viewport(width, height);
    }

    void clear_default_framebuffer(const glm::vec4& color) override {
        RenderTarget::unbind();
        Command::clear(color);
    }

    void invalidate_pipeline_state() override { PipelineState::reset_cache(); }

private:
    DeviceLimits limits_;
};

} // namespace

std::unique_ptr<Device> create_device(ProcLoader load_proc) {
    if (!load_proc) throw std::invalid_argument("An OpenGL function loader is required");
    if (device_active.exchange(true)) throw std::logic_error("Only one OpenGL device may be active");
    try {
        return std::make_unique<OpenGLDevice>(load_proc);
    } catch (...) {
        loading_proc = nullptr;
        device_active = false;
        throw;
    }
}

} // namespace vulchovy::rhi::gl
