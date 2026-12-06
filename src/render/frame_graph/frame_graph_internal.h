#pragma once

#include "render/frame_graph/frame_graph.h"

#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vulchovy::render::fg {

inline constexpr std::uint32_t kInvalidPass = std::numeric_limits<std::uint32_t>::max();

enum class ResourceOrigin : std::uint8_t {
    Transient = 0,
    Imported,
    Backbuffer,
};

struct SubresourceTracker {
    std::uint32_t              last_writer = kInvalidPass;
    std::vector<std::uint32_t> active_readers;
};

struct VirtualImage {
    std::string                 name;
    ImageDesc                   desc;
    ResourceOrigin              origin              = ResourceOrigin::Transient;
    bool                        is_backbuffer_depth = false;
    rhi::ImageUsage             inferred_usage      = rhi::ImageUsage::None;

    rhi::ResourceUsage          initial_usage       = rhi::ResourceUsage::Undefined;
    rhi::ResourceUsage          final_usage         = rhi::ResourceUsage::Undefined;
    PersistentImage*            export_target       = nullptr;

    std::uint32_t               first_pass          = kInvalidPass;
    std::uint32_t               last_pass           = kInvalidPass;
    bool                        live                = false;
    bool                        aliased_in_frame    = false;

    std::shared_ptr<rhi::Image> physical_image;
    std::vector<SubresourceTracker> subresources;

    std::uint32_t subresource_index(std::uint32_t mip, std::uint32_t layer) const noexcept {
        return layer * desc.mip_levels + mip;
    }

    std::uint32_t subresource_count() const noexcept {
        return desc.mip_levels * desc.array_layers;
    }
};

struct VirtualBuffer {
    std::string                  name;
    BufferDesc                   desc;
    ResourceOrigin               origin           = ResourceOrigin::Transient;
    rhi::BufferUsage             inferred_usage   = rhi::BufferUsage::None;

    rhi::ResourceUsage           initial_usage    = rhi::ResourceUsage::Undefined;
    rhi::ResourceUsage           final_usage      = rhi::ResourceUsage::Undefined;

    std::uint32_t                first_pass       = kInvalidPass;
    std::uint32_t                last_pass        = kInvalidPass;
    bool                         live             = false;

    std::shared_ptr<rhi::Buffer> physical_buffer;
    SubresourceTracker           tracker;
};

struct ImageAccess {
    ImageHandle                handle;
    rhi::ResourceUsage         usage = rhi::ResourceUsage::Undefined;
    rhi::ImageSubresourceRange range{};
    bool                       is_write = false;
};

struct BufferAccess {
    BufferHandle       handle;
    rhi::ResourceUsage usage    = rhi::ResourceUsage::Undefined;
    bool               is_write = false;
};

struct ColorAttachmentDecl {
    std::uint32_t              slot = 0;
    ImageHandle                handle;
    rhi::ColorAttachmentOps    ops;
    rhi::ImageSubresourceRange range{};
};

struct DepthAttachmentDecl {
    ImageHandle                handle;
    rhi::DepthAttachmentOps    ops;
    rhi::ImageSubresourceRange range{};
    bool                       read_only = false;
};

using ExecuteTrampoline = void (*)(void* fn_storage, const void* pass_data,
                                   const Resources& resources, RenderContext& ctx);

struct PassNode {
    std::uint32_t     id   = 0;
    PassType          type = PassType::Graphics;
    std::string       name;

    const void*       pass_data  = nullptr;
    void*             fn_storage = nullptr;
    ExecuteTrampoline trampoline = nullptr;

    bool                          side_effect = false;
    bool                          live        = false;
    std::uint32_t                 exec_order  = kInvalidPass;

    // Raw setup declarations
    std::vector<ImageAccess>            image_accesses;
    std::vector<BufferAccess>           buffer_accesses;
    std::vector<ColorAttachmentDecl>    color_attachments;
    std::optional<DepthAttachmentDecl>  depth_attachment;

    // DAG edges (predecessor pass IDs that must run before this pass)
    std::vector<std::uint32_t>          dependencies;

    // Compiled execution artifacts
    std::vector<std::uint16_t>          realize_images;
    std::vector<std::uint16_t>          release_images;
    std::vector<std::uint16_t>          realize_buffers;
    std::vector<std::uint16_t>          release_buffers;
    std::vector<rhi::ImageBarrier>      pre_image_barriers;
    std::vector<rhi::BufferBarrier>     pre_buffer_barriers;
    rhi::RenderingInfo                  rendering_info;
    rhi::AttachmentFormats              attachment_formats;
};

struct FrameGraph::Impl {
    explicit Impl(TransientPool& p) noexcept : pool(p) {}

    TransientPool&                 pool;
    std::uint16_t                  generation = 1;
    bool                           compiled   = false;

    std::vector<VirtualImage>      images;
    std::vector<VirtualBuffer>     buffers;
    std::vector<PassNode>          passes;

    // Live passes in execution order (indices into passes)
    std::vector<std::uint32_t>     compiled_passes;
    std::vector<rhi::ImageBarrier> epilogue_image_barriers;
    std::vector<rhi::BufferBarrier> epilogue_buffer_barriers;

    // Helper methods implemented in frame_graph.cpp / graphviz.cpp
    VirtualImage&        require_image(ImageHandle handle);
    const VirtualImage&  require_image(ImageHandle handle) const;
    VirtualBuffer&       require_buffer(BufferHandle handle);
    const VirtualBuffer& require_buffer(BufferHandle handle) const;

    rhi::ImageSubresourceRange normalize_range(const VirtualImage& img,
                                               rhi::ImageSubresourceRange range) const;

    // 5-stage compiler pipeline (implemented in compiler.cpp)
    std::vector<std::uint32_t> topological_sort() const;
    void cull_dead_passes(const std::vector<std::uint32_t>& topo_order);
    void analyze_lifetimes();
    void allocate_transients();
    void build_graphics_rendering_info(PassNode& pass, std::uint32_t exec_idx);
    void synthesize_barriers_and_rendering();
};

} // namespace vulchovy::render::fg
