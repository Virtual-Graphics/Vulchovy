#pragma once

#include "rhi/image_view.h"

#include <array>
#include <cstdint>
#include <glm/vec4.hpp>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vulchovy::rhi {

inline constexpr std::uint32_t kMaxColorAttachments = 8;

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

// Attachment format signature for Vulkan dynamic rendering PSO compatibility.
struct AttachmentFormats {
    std::array<ImageFormat, kMaxColorAttachments> color_formats{};
    std::uint32_t                                 color_count = 0;
    std::optional<ImageFormat>                    depth_format;
    std::uint32_t                                 samples = 1;

    bool operator==(const AttachmentFormats&) const = default;
};

// Renders to the full extent of single-layer 2D views (up to kMaxColorAttachments MRTs),
// or to the host's window framebuffer when window_output is set (views are then ignored).
// Stencil is untouched.
struct RenderingInfo {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    bool window_output = false;
    std::vector<RenderingAttachment<ColorAttachmentOps>> colors;
    std::optional<RenderingAttachment<DepthAttachmentOps>> depth;
    std::string debug_name;
};

} // namespace vulchovy::rhi
