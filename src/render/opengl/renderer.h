#pragma once

#include "gfx/device.h"
#include "render/renderer_backend.h"

namespace vulchovy::render::detail {

std::unique_ptr<RendererBackend> create_opengl_renderer(const gfx::Device& device, const gfx::LogSink& log);

} // namespace vulchovy::render::detail
