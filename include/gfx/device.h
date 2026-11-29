#pragma once

#include "gfx/render_target.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>

namespace vulchovy::render {
class Renderer;
namespace detail {
class RendererBackend;
}
}

namespace vulchovy::gfx {

enum class LogLevel { Trace, Debug, Info, Warning, Error };

// The message is valid only during the callback.
using LogSink = std::function<void(LogLevel, std::string_view)>;

struct DeviceOptions {
    LogSink log;
};

struct DeviceLimits {
    std::uint32_t max_texture_size = 0;
    std::uint32_t max_render_target_width = 0;
    std::uint32_t max_render_target_height = 0;
};

// A device outlives its renderers and render targets.
class Device {
public:
    virtual ~Device() = default;
    virtual const DeviceLimits& limits() const = 0;
    virtual std::unique_ptr<RenderTarget> create_render_target(const RenderTarget::Spec& spec) = 0;

private:
    friend class render::Renderer;
    virtual std::unique_ptr<render::detail::RendererBackend> create_renderer() = 0;
};

} // namespace vulchovy::gfx
