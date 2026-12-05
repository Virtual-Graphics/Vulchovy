#pragma once

#include "rhi/image_view.h"

#include <glm/vec4.hpp>
#include <memory>
#include <optional>
#include <string>

namespace vulchovy::rhi {

enum class LoadOp { Load, Clear, DontCare };
enum class StoreOp { Store, DontCare };

template<class ClearValue>
struct AttachmentOps {
    LoadOp     load  = LoadOp::Load;
    StoreOp    store = StoreOp::Store;
    ClearValue clear = ClearValue(0);
};

using ColorAttachmentOps = AttachmentOps<glm::vec4>;
using DepthAttachmentOps = AttachmentOps<float>;

template<class Ops>
struct RenderingAttachment {
    std::shared_ptr<ImageView> view;
    Ops ops;
};

// Renders to the full extent of single-layer 2D views, or to the host's
// window framebuffer when window_output is set (views are then ignored).
// Stencil is untouched.
struct RenderingInfo {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    bool window_output = false;
    std::optional<RenderingAttachment<ColorAttachmentOps>> color;
    std::optional<RenderingAttachment<DepthAttachmentOps>> depth;
    std::string debug_name;
};

} // namespace vulchovy::rhi
