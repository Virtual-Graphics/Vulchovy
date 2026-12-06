#pragma once

#include "rhi/buffer.h"
#include "rhi/image.h"
#include "rhi/image_view.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace vulchovy::rhi {

// Semantic resource usage unifying Frame Graph state tracking and Vulkan synchronization2.
enum class ResourceUsage : std::uint32_t {
    Undefined = 0,

    // Raster attachments
    ColorAttachmentWrite,
    ColorAttachmentReadWrite,
    DepthStencilWrite,
    DepthStencilReadOnly,

    // Shader reads / writes
    VertexShaderRead,
    FragmentShaderRead,
    ComputeShaderRead,
    ShaderRead, // Multi-stage shader read (vertex + fragment + compute)
    ComputeShaderWrite,
    ComputeShaderReadWrite,

    // Combined read-only state (e.g., depth test + fragment depth sampling in the same pass)
    DepthStencilReadOnlyAndFragmentRead,

    // Fixed-function buffer usages
    VertexBuffer,
    IndexBuffer,
    UniformBuffer,
    IndirectBuffer,

    // Transfers & presentation
    TransferSrc,
    TransferDst,
    Present,
};

enum class PipelineStage : std::uint32_t {
    None                  = 0,
    TopOfPipe             = 1u << 0,
    DrawIndirect          = 1u << 1,
    VertexInput           = 1u << 2,
    VertexShader          = 1u << 3,
    EarlyFragmentTests    = 1u << 4,
    FragmentShader        = 1u << 5,
    LateFragmentTests     = 1u << 6,
    ColorAttachmentOutput = 1u << 7,
    ComputeShader         = 1u << 8,
    Transfer              = 1u << 9,
    BottomOfPipe          = 1u << 10,
    AllCommands           = 1u << 11,
};

constexpr PipelineStage operator|(PipelineStage lhs, PipelineStage rhs) noexcept {
    return static_cast<PipelineStage>(static_cast<std::uint32_t>(lhs) | static_cast<std::uint32_t>(rhs));
}

constexpr bool has_stage(PipelineStage value, PipelineStage required) noexcept {
    const auto bits = static_cast<std::uint32_t>(value);
    const auto mask = static_cast<std::uint32_t>(required);
    return (bits & mask) == mask;
}

enum class AccessFlags : std::uint32_t {
    None                 = 0,
    IndirectCommandRead  = 1u << 0,
    IndexRead            = 1u << 1,
    VertexAttributeRead  = 1u << 2,
    UniformRead          = 1u << 3,
    ShaderRead           = 1u << 4,
    ShaderWrite          = 1u << 5,
    ColorAttachmentRead  = 1u << 6,
    ColorAttachmentWrite = 1u << 7,
    DepthStencilRead     = 1u << 8,
    DepthStencilWrite    = 1u << 9,
    TransferRead         = 1u << 10,
    TransferWrite        = 1u << 11,
    MemoryRead           = 1u << 12,
    MemoryWrite          = 1u << 13,
};

constexpr AccessFlags operator|(AccessFlags lhs, AccessFlags rhs) noexcept {
    return static_cast<AccessFlags>(static_cast<std::uint32_t>(lhs) | static_cast<std::uint32_t>(rhs));
}

constexpr bool has_access(AccessFlags value, AccessFlags required) noexcept {
    const auto bits = static_cast<std::uint32_t>(value);
    const auto mask = static_cast<std::uint32_t>(required);
    return (bits & mask) == mask;
}

enum class ImageLayout : std::uint8_t {
    Undefined = 0,
    General,
    ColorAttachment,
    DepthStencilAttachment,
    DepthStencilReadOnly,
    ShaderReadOnly,
    TransferSrc,
    TransferDst,
    Present,
};

struct ImageBarrier {
    const Image*          image   = nullptr;
    ImageSubresourceRange range{};
    ResourceUsage         before  = ResourceUsage::Undefined;
    ResourceUsage         after   = ResourceUsage::Undefined;
    // True when previous contents may be discarded (first use or intra-frame alias reuse -> Vulkan oldLayout = UNDEFINED).
    bool                  discard = false;

    bool operator==(const ImageBarrier&) const = default;
};

struct BufferBarrier {
    const Buffer* buffer       = nullptr;
    std::size_t   offset_bytes = 0;
    std::size_t   size_bytes   = 0; // 0 means whole buffer from offset_bytes
    ResourceUsage before       = ResourceUsage::Undefined;
    ResourceUsage after        = ResourceUsage::Undefined;

    bool operator==(const BufferBarrier&) const = default;
};

struct BarrierBatch {
    std::span<const ImageBarrier>  images;
    std::span<const BufferBarrier> buffers;

    bool empty() const noexcept { return images.empty() && buffers.empty(); }
};

constexpr bool is_write_usage(ResourceUsage usage) noexcept {
    switch (usage) {
    case ResourceUsage::ColorAttachmentWrite:
    case ResourceUsage::ColorAttachmentReadWrite:
    case ResourceUsage::DepthStencilWrite:
    case ResourceUsage::ComputeShaderWrite:
    case ResourceUsage::ComputeShaderReadWrite:
    case ResourceUsage::TransferDst:
        return true;
    default:
        return false;
    }
}

constexpr bool is_read_usage(ResourceUsage usage) noexcept {
    switch (usage) {
    case ResourceUsage::ColorAttachmentReadWrite:
    case ResourceUsage::DepthStencilReadOnly:
    case ResourceUsage::VertexShaderRead:
    case ResourceUsage::FragmentShaderRead:
    case ResourceUsage::ComputeShaderRead:
    case ResourceUsage::ShaderRead:
    case ResourceUsage::ComputeShaderReadWrite:
    case ResourceUsage::DepthStencilReadOnlyAndFragmentRead:
    case ResourceUsage::VertexBuffer:
    case ResourceUsage::IndexBuffer:
    case ResourceUsage::UniformBuffer:
    case ResourceUsage::IndirectBuffer:
    case ResourceUsage::TransferSrc:
    case ResourceUsage::Present:
        return true;
    default:
        return false;
    }
}

constexpr bool is_depth_usage(ResourceUsage usage) noexcept {
    return usage == ResourceUsage::DepthStencilWrite ||
           usage == ResourceUsage::DepthStencilReadOnly ||
           usage == ResourceUsage::DepthStencilReadOnlyAndFragmentRead;
}

constexpr ImageLayout usage_to_layout(ResourceUsage usage) noexcept {
    switch (usage) {
    case ResourceUsage::Undefined:
        return ImageLayout::Undefined;
    case ResourceUsage::ColorAttachmentWrite:
    case ResourceUsage::ColorAttachmentReadWrite:
        return ImageLayout::ColorAttachment;
    case ResourceUsage::DepthStencilWrite:
        return ImageLayout::DepthStencilAttachment;
    case ResourceUsage::DepthStencilReadOnly:
    case ResourceUsage::DepthStencilReadOnlyAndFragmentRead:
        return ImageLayout::DepthStencilReadOnly;
    case ResourceUsage::VertexShaderRead:
    case ResourceUsage::FragmentShaderRead:
    case ResourceUsage::ComputeShaderRead:
    case ResourceUsage::ShaderRead:
        return ImageLayout::ShaderReadOnly;
    case ResourceUsage::ComputeShaderWrite:
    case ResourceUsage::ComputeShaderReadWrite:
        return ImageLayout::General;
    case ResourceUsage::TransferSrc:
        return ImageLayout::TransferSrc;
    case ResourceUsage::TransferDst:
        return ImageLayout::TransferDst;
    case ResourceUsage::Present:
        return ImageLayout::Present;
    default:
        return ImageLayout::Undefined;
    }
}

constexpr PipelineStage usage_to_stage(ResourceUsage usage) noexcept {
    switch (usage) {
    case ResourceUsage::Undefined:
        return PipelineStage::TopOfPipe;
    case ResourceUsage::ColorAttachmentWrite:
    case ResourceUsage::ColorAttachmentReadWrite:
        return PipelineStage::ColorAttachmentOutput;
    case ResourceUsage::DepthStencilWrite:
    case ResourceUsage::DepthStencilReadOnly:
        return PipelineStage::EarlyFragmentTests | PipelineStage::LateFragmentTests;
    case ResourceUsage::VertexShaderRead:
        return PipelineStage::VertexShader;
    case ResourceUsage::FragmentShaderRead:
        return PipelineStage::FragmentShader;
    case ResourceUsage::ComputeShaderRead:
    case ResourceUsage::ComputeShaderWrite:
    case ResourceUsage::ComputeShaderReadWrite:
        return PipelineStage::ComputeShader;
    case ResourceUsage::ShaderRead:
        return PipelineStage::VertexShader | PipelineStage::FragmentShader | PipelineStage::ComputeShader;
    case ResourceUsage::DepthStencilReadOnlyAndFragmentRead:
        return PipelineStage::EarlyFragmentTests | PipelineStage::LateFragmentTests | PipelineStage::FragmentShader;
    case ResourceUsage::VertexBuffer:
    case ResourceUsage::IndexBuffer:
        return PipelineStage::VertexInput;
    case ResourceUsage::UniformBuffer:
        return PipelineStage::VertexShader | PipelineStage::FragmentShader | PipelineStage::ComputeShader;
    case ResourceUsage::IndirectBuffer:
        return PipelineStage::DrawIndirect;
    case ResourceUsage::TransferSrc:
    case ResourceUsage::TransferDst:
        return PipelineStage::Transfer;
    case ResourceUsage::Present:
        return PipelineStage::BottomOfPipe;
    }
    return PipelineStage::AllCommands;
}

constexpr AccessFlags usage_to_access(ResourceUsage usage) noexcept {
    switch (usage) {
    case ResourceUsage::Undefined:
    case ResourceUsage::Present:
        return AccessFlags::None;
    case ResourceUsage::ColorAttachmentWrite:
        return AccessFlags::ColorAttachmentWrite;
    case ResourceUsage::ColorAttachmentReadWrite:
        return AccessFlags::ColorAttachmentRead | AccessFlags::ColorAttachmentWrite;
    case ResourceUsage::DepthStencilWrite:
        return AccessFlags::DepthStencilRead | AccessFlags::DepthStencilWrite;
    case ResourceUsage::DepthStencilReadOnly:
        return AccessFlags::DepthStencilRead;
    case ResourceUsage::VertexShaderRead:
    case ResourceUsage::FragmentShaderRead:
    case ResourceUsage::ComputeShaderRead:
    case ResourceUsage::ShaderRead:
        return AccessFlags::ShaderRead;
    case ResourceUsage::ComputeShaderWrite:
        return AccessFlags::ShaderWrite;
    case ResourceUsage::ComputeShaderReadWrite:
        return AccessFlags::ShaderRead | AccessFlags::ShaderWrite;
    case ResourceUsage::DepthStencilReadOnlyAndFragmentRead:
        return AccessFlags::DepthStencilRead | AccessFlags::ShaderRead;
    case ResourceUsage::VertexBuffer:
        return AccessFlags::VertexAttributeRead;
    case ResourceUsage::IndexBuffer:
        return AccessFlags::IndexRead;
    case ResourceUsage::UniformBuffer:
        return AccessFlags::UniformRead;
    case ResourceUsage::IndirectBuffer:
        return AccessFlags::IndirectCommandRead;
    case ResourceUsage::TransferSrc:
        return AccessFlags::TransferRead;
    case ResourceUsage::TransferDst:
        return AccessFlags::TransferWrite;
    }
    return AccessFlags::None;
}

constexpr ImageUsage usage_to_image_usage(ResourceUsage usage) noexcept {
    switch (usage) {
    case ResourceUsage::ColorAttachmentWrite:
    case ResourceUsage::ColorAttachmentReadWrite:
        return ImageUsage::ColorAttachment;
    case ResourceUsage::DepthStencilWrite:
    case ResourceUsage::DepthStencilReadOnly:
        return ImageUsage::DepthStencilAttachment;
    case ResourceUsage::DepthStencilReadOnlyAndFragmentRead:
        return ImageUsage::DepthStencilAttachment | ImageUsage::Sampled;
    case ResourceUsage::VertexShaderRead:
    case ResourceUsage::FragmentShaderRead:
    case ResourceUsage::ComputeShaderRead:
    case ResourceUsage::ShaderRead:
        return ImageUsage::Sampled;
    case ResourceUsage::ComputeShaderWrite:
    case ResourceUsage::ComputeShaderReadWrite:
        return ImageUsage::Storage;
    case ResourceUsage::TransferSrc:
        return ImageUsage::TransferSource;
    case ResourceUsage::TransferDst:
        return ImageUsage::TransferDestination;
    default:
        return ImageUsage::None;
    }
}

constexpr BufferUsage usage_to_buffer_usage(ResourceUsage usage) noexcept {
    switch (usage) {
    case ResourceUsage::VertexBuffer:
        return BufferUsage::Vertex;
    case ResourceUsage::IndexBuffer:
        return BufferUsage::Index;
    case ResourceUsage::UniformBuffer:
        return BufferUsage::Uniform;
    case ResourceUsage::IndirectBuffer:
        return BufferUsage::Indirect;
    case ResourceUsage::VertexShaderRead:
    case ResourceUsage::FragmentShaderRead:
    case ResourceUsage::ComputeShaderRead:
    case ResourceUsage::ShaderRead:
    case ResourceUsage::ComputeShaderWrite:
    case ResourceUsage::ComputeShaderReadWrite:
        return BufferUsage::Storage;
    case ResourceUsage::TransferSrc:
        return BufferUsage::TransferSrc;
    case ResourceUsage::TransferDst:
        return BufferUsage::TransferDst;
    default:
        return BufferUsage::None;
    }
}

// Merges two read-only usages within the same pass if they share a compatible Vulkan image layout.
constexpr std::optional<ResourceUsage> merge_compatible_read_usage(ResourceUsage a, ResourceUsage b) noexcept {
    if (is_write_usage(a) || is_write_usage(b)) return std::nullopt;
    if (a == b) return a;
    if (a == ResourceUsage::Undefined) return b;
    if (b == ResourceUsage::Undefined) return a;

    // Depth read-only + fragment shader read share DEPTH_STENCIL_READ_ONLY_OPTIMAL.
    const auto is_depth_or_frag = [](ResourceUsage u) {
        return u == ResourceUsage::DepthStencilReadOnly ||
               u == ResourceUsage::FragmentShaderRead ||
               u == ResourceUsage::DepthStencilReadOnlyAndFragmentRead;
    };
    if (is_depth_or_frag(a) && is_depth_or_frag(b)) {
        return ResourceUsage::DepthStencilReadOnlyAndFragmentRead;
    }

    // Multiple shader read stages share SHADER_READ_ONLY_OPTIMAL.
    const auto is_shader_read = [](ResourceUsage u) {
        return u == ResourceUsage::VertexShaderRead ||
               u == ResourceUsage::FragmentShaderRead ||
               u == ResourceUsage::ComputeShaderRead ||
               u == ResourceUsage::ShaderRead;
    };
    if (is_shader_read(a) && is_shader_read(b)) {
        return ResourceUsage::ShaderRead;
    }

    return std::nullopt;
}

} // namespace vulchovy::rhi
