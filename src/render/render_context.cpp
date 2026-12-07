#include "render/render_context.h"

#include "render/frame/frame.h"

#include <stdexcept>
#include <utility>

namespace vulchovy::render {

RenderContext::RenderContext(rhi::Device& device, rhi::CommandBuffer& commands) noexcept
    : device_(device), commands_(commands), frame_(nullptr) {}

RenderContext::RenderContext(rhi::Device& device, Frame& frame) noexcept
    : device_(device), commands_(frame.commands()), frame_(&frame) {}

UniformAllocation RenderContext::allocate_uniform(std::span<const std::byte> bytes) {
    if (!frame_) {
        throw std::logic_error("Uniform allocation requires a frame-backed RenderContext");
    }
    return frame_->allocate_uniform(bytes);
}

void RenderContext::bind_uniform(std::uint32_t binding, const UniformAllocation& allocation) {
    if (!allocation.buffer) {
        throw std::invalid_argument("Uniform allocation is empty");
    }
    commands_.bind_uniform_buffer(binding, *allocation.buffer, allocation.offset, allocation.size);
}

void RenderContext::defer_release(std::shared_ptr<const void> resource) {
    if (frame_) {
        frame_->defer_release(std::move(resource));
    }
}

} // namespace vulchovy::render
