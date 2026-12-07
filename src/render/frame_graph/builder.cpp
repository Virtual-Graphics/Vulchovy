#include "render/frame_graph/builder.h"
#include "render/frame_graph/frame_graph.h"
#include "rhi/log.h"

#include <stdexcept>
#include <utility>

namespace vulchovy::render::fg {
namespace {

bool ranges_overlap(const rhi::ImageSubresourceRange& a, const rhi::ImageSubresourceRange& b) noexcept {
    return a.base_mip_level < (b.base_mip_level + b.mip_level_count) &&
           b.base_mip_level < (a.base_mip_level + a.mip_level_count) &&
           a.base_array_layer < (b.base_array_layer + b.array_layer_count) &&
           b.base_array_layer < (a.base_array_layer + a.array_layer_count);
}

void validate_usage_direction(rhi::ResourceUsage usage, bool is_write) {
    if (usage == rhi::ResourceUsage::Undefined) {
        throw std::invalid_argument("Pass access cannot use ResourceUsage::Undefined");
    }
    if (is_write && !rhi::is_write_usage(usage)) {
        throw std::invalid_argument("Builder::write() requires a write ResourceUsage");
    }
    if (!is_write && rhi::is_write_usage(usage)) {
        throw std::invalid_argument("Builder::read() cannot use a write ResourceUsage");
    }
}

} // namespace

ImageHandle Builder::create_image(std::string_view name, const ImageDesc& desc) {
    if (graph_.compiled_) throw std::logic_error("Cannot create resources after FrameGraph::compile()");
    if (desc.extent.width == 0 || desc.extent.height == 0 || desc.extent.depth == 0 ||
        desc.mip_levels == 0 || desc.array_layers == 0 || desc.samples == 0) {
        throw std::invalid_argument("Transient ImageDesc dimensions, mips, layers, and samples must be non-zero");
    }
    const auto idx = static_cast<std::uint16_t>(graph_.images_.size());
    graph_.images_.push_back(detail::VirtualImage{ .name = std::string(name), .desc = desc });
    return ImageHandle{ idx, graph_.generation_ };
}

BufferHandle Builder::create_buffer(std::string_view name, const BufferDesc& desc) {
    if (graph_.compiled_) throw std::logic_error("Cannot create resources after FrameGraph::compile()");
    if (desc.size_bytes == 0) throw std::invalid_argument("Transient BufferDesc size_bytes must be non-zero");
    const auto idx = static_cast<std::uint16_t>(graph_.buffers_.size());
    graph_.buffers_.push_back(detail::VirtualBuffer{ .name = std::string(name), .desc = desc });
    return BufferHandle{ idx, graph_.generation_ };
}

ImageHandle Builder::read(ImageHandle image, rhi::ResourceUsage usage, rhi::ImageSubresourceRange range) {
    return declare_image_access(image, usage, range, false);
}

ImageHandle Builder::write(ImageHandle image, rhi::ResourceUsage usage, rhi::ImageSubresourceRange range) {
    return declare_image_access(image, usage, range, true);
}

BufferHandle Builder::read(BufferHandle buffer, rhi::ResourceUsage usage) {
    return declare_buffer_access(buffer, usage, false);
}

BufferHandle Builder::write(BufferHandle buffer, rhi::ResourceUsage usage) {
    return declare_buffer_access(buffer, usage, true);
}

void Builder::set_side_effect(bool value) {
    graph_.passes_[pass_index_].side_effect = value;
}

ImageHandle Builder::declare_image_access(ImageHandle image, rhi::ResourceUsage usage,
                                          rhi::ImageSubresourceRange raw_range, bool is_write) {
    validate_usage_direction(usage, is_write);
    const auto& v    = graph_.require_image(image);
    auto& pass       = graph_.passes_[pass_index_];
    const auto range = graph_.normalize_range(v, raw_range);

    if (v.origin == detail::ResourceOrigin::Backbuffer &&
        usage != rhi::ResourceUsage::ColorAttachmentWrite &&
        usage != rhi::ResourceUsage::ColorAttachmentReadWrite &&
        usage != rhi::ResourceUsage::DepthStencilWrite &&
        usage != rhi::ResourceUsage::DepthStencilReadOnly) {
        throw std::invalid_argument("Window backbuffer cannot be sampled or used outside raster attachments");
    }

    for (auto& existing : pass.image_accesses) {
        if (existing.handle != image || !ranges_overlap(existing.range, range)) continue;
        const auto merged = rhi::merge_compatible_read_usage(existing.usage, usage);
        if (!merged) {
            rhi::log::error("[Frame Graph][Builder]\tConflicting image subresource accesses in pass '{}'", pass.name);
            throw std::logic_error("Conflicting accesses to the same image subresource within pass '" + pass.name + "'");
        }
        if (existing.range == range) {
            existing.usage = *merged;
            return image;
        }
    }

    pass.image_accesses.push_back(detail::ImageAccess{ image, usage, range, is_write });
    return image;
}

BufferHandle Builder::declare_buffer_access(BufferHandle buffer, rhi::ResourceUsage usage, bool is_write) {
    validate_usage_direction(usage, is_write);
    (void)graph_.require_buffer(buffer);
    auto& pass = graph_.passes_[pass_index_];

    for (auto& existing : pass.buffer_accesses) {
        if (existing.handle != buffer) continue;
        const auto merged = rhi::merge_compatible_read_usage(existing.usage, usage);
        if (!merged) {
            rhi::log::error("[Frame Graph][Builder]\tConflicting buffer accesses in pass '{}'", pass.name);
            throw std::logic_error("Conflicting accesses to the same buffer within pass '" + pass.name + "'");
        }
        existing.usage = *merged;
        return buffer;
    }

    pass.buffer_accesses.push_back(detail::BufferAccess{ buffer, usage, is_write });
    return buffer;
}

ImageHandle GraphicsBuilder::write_color(std::uint32_t slot, ImageHandle image,
                                         rhi::ColorAttachmentOps ops, rhi::ImageSubresourceRange raw_range) {
    if (slot >= rhi::kMaxColorAttachments) throw std::out_of_range("Color attachment slot exceeds kMaxColorAttachments");
    auto& pass = graph_.passes_[pass_index_];
    for (const auto& c : pass.color_attachments) {
        if (c.slot == slot) throw std::logic_error("Duplicate color attachment slot in pass '" + pass.name + "'");
    }

    const auto& v    = graph_.require_image(image);
    const auto range = graph_.normalize_range(v, raw_range);
    if (range.mip_level_count != 1 || range.array_layer_count != 1) {
        throw std::invalid_argument("Color attachment must target a single mip and layer");
    }
    if (rhi::is_depth_format(v.desc.format)) {
        throw std::invalid_argument("Cannot bind a depth/stencil image as a color attachment");
    }

    const auto usage = (ops.load == rhi::LoadOp::Load)
                           ? rhi::ResourceUsage::ColorAttachmentReadWrite
                           : rhi::ResourceUsage::ColorAttachmentWrite;
    declare_image_access(image, usage, range, true);
    pass.color_attachments.push_back(detail::ColorAttachmentDecl{ slot, image, ops, range });
    return image;
}

ImageHandle GraphicsBuilder::write_depth(ImageHandle image, rhi::DepthAttachmentOps ops,
                                         rhi::ImageSubresourceRange raw_range) {
    auto& pass = graph_.passes_[pass_index_];
    if (pass.depth_attachment) throw std::logic_error("Duplicate depth attachment in pass '" + pass.name + "'");

    const auto& v    = graph_.require_image(image);
    const auto range = graph_.normalize_range(v, raw_range);
    if (range.mip_level_count != 1 || range.array_layer_count != 1) {
        throw std::invalid_argument("Depth attachment must target a single mip and layer");
    }
    if (!rhi::is_depth_format(v.desc.format)) {
        throw std::invalid_argument("Depth attachment requires a depth/stencil format");
    }

    declare_image_access(image, rhi::ResourceUsage::DepthStencilWrite, range, true);
    pass.depth_attachment = detail::DepthAttachmentDecl{ image, ops, range, false };
    return image;
}

ImageHandle GraphicsBuilder::read_depth(ImageHandle image, rhi::ImageSubresourceRange raw_range) {
    auto& pass = graph_.passes_[pass_index_];
    if (pass.depth_attachment) throw std::logic_error("Duplicate depth attachment in pass '" + pass.name + "'");

    const auto& v    = graph_.require_image(image);
    const auto range = graph_.normalize_range(v, raw_range);
    if (range.mip_level_count != 1 || range.array_layer_count != 1) {
        throw std::invalid_argument("Depth attachment must target a single mip and layer");
    }
    if (!rhi::is_depth_format(v.desc.format)) {
        throw std::invalid_argument("Depth attachment requires a depth/stencil format");
    }

    declare_image_access(image, rhi::ResourceUsage::DepthStencilReadOnly, range, false);
    pass.depth_attachment = detail::DepthAttachmentDecl{
        image, { .load = rhi::LoadOp::Load, .store = rhi::StoreOp::DontCare }, range, true
    };
    return image;
}

} // namespace vulchovy::render::fg
