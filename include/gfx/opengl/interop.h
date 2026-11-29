#pragma once

#include <cstdint>
#include <glm/vec4.hpp>

namespace vulchovy::gfx {
class RenderTarget;

namespace opengl {

// Returned name is borrowed and stays valid until the target is resized or destroyed.
std::uint32_t color_texture_name(const RenderTarget& target);
void bind_render_target(const RenderTarget& target);
void bind_default_framebuffer(std::uint32_t width, std::uint32_t height);
void clear_default_framebuffer(const glm::vec4& color);
void invalidate_pipeline_state();

} // namespace opengl
} // namespace vulchovy::gfx
