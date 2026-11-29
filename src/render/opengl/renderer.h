#pragma once

#include "rhi/device.h"
#include "render/renderer_backend.h"

namespace vulchovy::render::detail {

std::unique_ptr<RendererBackend> create_opengl_renderer(const rhi::Device& device, const rhi::LogSink& log);

} // namespace vulchovy::render::detail
