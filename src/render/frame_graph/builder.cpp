#include "render/frame_graph/builder.h"
#include "frame_graph_internal.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace vulchovy::render::fg {
namespace {

void add_unique_dependency(PassNode& pass, std::uint32_t pred) {
    if (pred == kInvalidPass || pred == pass.id) return;
    if (std::find(pass.dependencies.begin(), pass.dependencies.end(), pred) == pass.dependencies.end()) {
        pass.dependencies.push_back(pred);
    }
}

bool ranges_overlap(const rhi::ImageSubresourceRange& a, const rhi::ImageSubresourceRange& b) noexcept {
    const bool mip_overlap = a.base_mip_level < (b.base_mip_level + b.mip_level_count) &&
                             b.base_mip_level < (a.base_mip_level + a.mip_level_count);
    const bool layer_overlap = a.base_array_layer < (b.base_array_layer + b.array_layer_count) &&
                               b.base_array_layer < (a.base_array_layer + a.array_layer_count);
    return mip_overlap && layer_overlap;
}

void record_tracker_dependency(PassNode& pass, SubresourceTracker& tracker, std::uint32_t pass_index, bool is_write) {
    if (is_write) {
        add_unique_dependency(pass, tracker.last_writer);
        for (const std::uint32_t reader : tracker.active_readers) {
            add_unique_dependency(pass, reader);
        }
        tracker.last_writer = pass_index;
        tracker.active_readers.clear();
    } else {
        add_unique_dependency(pass, tracker.last_writer);
        if (std::find(tracker.active_readers.begin(), tracker.active_readers.end(), pass_index) ==
            tracker.active_readers.end()) {
            tracker.active_readers.push_back(pass_index);
        }
    }
}

} // namespace

// ---------------------------------------------------------------------------
// Builder / GraphicsBuilder public API
// ---------------------------------------------------------------------------

ImageHandle Builder::create_image(std::string_view name, const ImageDesc& desc) {
    return graph_.create_image_internal(pass_index_, name, desc);
}

BufferHandle Builder::create_buffer(std::string_view name, const BufferDesc& desc) {
    return graph_.create_buffer_internal(pass_index_, name, desc);
}

ImageHandle Builder::read(ImageHandle image, rhi::ResourceUsage usage, rhi::ImageSubresourceRange range) {
    return graph_.declare_image_access(pass_index_, image, usage, range, false);
}

ImageHandle Builder::write(ImageHandle image, rhi::ResourceUsage usage, rhi::ImageSubresourceRange range) {
    return graph_.declare_image_access(pass_index_, image, usage, range, true);
}

BufferHandle Builder::read(BufferHandle buffer, rhi::ResourceUsage usage) {
    return graph_.declare_buffer_access(pass_index_, buffer, usage, false);
}

BufferHandle Builder::write(BufferHandle buffer, rhi::ResourceUsage usage) {
    return graph_.declare_buffer_access(pass_index_, buffer, usage, true);
}

void Builder::set_side_effect(bool value) {
    graph_.set_pass_side_effect(pass_index_, value);
}

ImageHandle GraphicsBuilder::write_color(std::uint32_t slot, ImageHandle image,
                                         rhi::ColorAttachmentOps ops, rhi::ImageSubresourceRange range) {
    graph_.declare_color_attachment(pass_index_, slot, image, ops, range);
    return image;
}

ImageHandle GraphicsBuilder::write_depth(ImageHandle image, rhi::DepthAttachmentOps ops,
                                         rhi::ImageSubresourceRange range) {
    graph_.declare_depth_attachment(pass_index_, image, ops, range, false);
    return image;
}

ImageHandle GraphicsBuilder::read_depth(ImageHandle image, rhi::ImageSubresourceRange range) {
    graph_.declare_depth_attachment(pass_index_, image,
                                    rhi::DepthAttachmentOps{ .load = rhi::LoadOp::Load, .store = rhi::StoreOp::DontCare },
                                    range, true);
    return image;
}

// ---------------------------------------------------------------------------
// FrameGraph setup hooks
// ---------------------------------------------------------------------------

ImageHandle FrameGraph::create_image_internal(std::uint32_t /*pass_index*/, std::string_view name, const ImageDesc& desc) {
    if (impl_->compiled) throw std::logic_error("Cannot create resources after FrameGraph::compile()");
    if (desc.extent.width == 0 || desc.extent.height == 0 || desc.extent.depth == 0 ||
        desc.mip_levels == 0 || desc.array_layers == 0 || desc.samples == 0) {
        throw std::invalid_argument("Transient ImageDesc dimensions, mips, layers, and samples must be non-zero");
    }
    if (impl_->images.size() >= kInvalidResourceIndex) throw std::runtime_error("FrameGraph image limit exceeded");

    VirtualImage v;
    v.name   = std::string(name);
    v.desc   = desc;
    v.origin = ResourceOrigin::Transient;
    v.subresources.resize(v.subresource_count());

    const auto idx = static_cast<std::uint16_t>(impl_->images.size());
    impl_->images.push_back(std::move(v));
    return ImageHandle{ idx, impl_->generation };
}

BufferHandle FrameGraph::create_buffer_internal(std::uint32_t /*pass_index*/, std::string_view name, const BufferDesc& desc) {
    if (impl_->compiled) throw std::logic_error("Cannot create resources after FrameGraph::compile()");
    if (desc.size_bytes == 0) throw std::invalid_argument("Transient BufferDesc size_bytes must be non-zero");
    if (impl_->buffers.size() >= kInvalidResourceIndex) throw std::runtime_error("FrameGraph buffer limit exceeded");

    VirtualBuffer v;
    v.name   = std::string(name);
    v.desc   = desc;
    v.origin = ResourceOrigin::Transient;

    const auto idx = static_cast<std::uint16_t>(impl_->buffers.size());
    impl_->buffers.push_back(std::move(v));
    return BufferHandle{ idx, impl_->generation };
}

ImageHandle FrameGraph::declare_image_access(std::uint32_t pass_index, ImageHandle image, rhi::ResourceUsage usage,
                                             rhi::ImageSubresourceRange raw_range, bool is_write_call) {
    if (usage == rhi::ResourceUsage::Undefined) {
        throw std::invalid_argument("Pass resource access cannot use ResourceUsage::Undefined");
    }
    if (is_write_call && !rhi::is_write_usage(usage)) {
        throw std::invalid_argument("Builder::write() requires a write ResourceUsage");
    }
    if (!is_write_call && rhi::is_write_usage(usage)) {
        throw std::invalid_argument("Builder::read() cannot use a write ResourceUsage");
    }

    auto& v          = impl_->require_image(image);
    auto& pass       = impl_->passes[pass_index];
    const auto range = impl_->normalize_range(v, raw_range);

    if (v.origin == ResourceOrigin::Backbuffer &&
        usage != rhi::ResourceUsage::ColorAttachmentWrite &&
        usage != rhi::ResourceUsage::ColorAttachmentReadWrite &&
        usage != rhi::ResourceUsage::DepthStencilWrite &&
        usage != rhi::ResourceUsage::DepthStencilReadOnly) {
        throw std::invalid_argument("Window backbuffer cannot be sampled or used outside raster attachments");
    }

    bool merged_exact = false;
    for (auto& existing : pass.image_accesses) {
        if (existing.handle != image || !ranges_overlap(existing.range, range)) continue;
        const auto merged = rhi::merge_compatible_read_usage(existing.usage, usage);
        if (!merged) {
            throw std::logic_error("Conflicting accesses to the same image subresource within pass '" + pass.name + "'");
        }
        if (existing.range == range) {
            existing.usage = *merged;
            merged_exact   = true;
            break;
        }
    }
    if (!merged_exact) {
        pass.image_accesses.push_back(ImageAccess{
            .handle   = image,
            .usage    = usage,
            .range    = range,
            .is_write = is_write_call,
        });
    }

    for (std::uint32_t layer = range.base_array_layer; layer < range.base_array_layer + range.array_layer_count; ++layer) {
        for (std::uint32_t mip = range.base_mip_level; mip < range.base_mip_level + range.mip_level_count; ++mip) {
            record_tracker_dependency(pass, v.subresources[v.subresource_index(mip, layer)], pass_index, is_write_call);
        }
    }

    return image;
}

BufferHandle FrameGraph::declare_buffer_access(std::uint32_t pass_index, BufferHandle buffer,
                                               rhi::ResourceUsage usage, bool is_write_call) {
    if (usage == rhi::ResourceUsage::Undefined) {
        throw std::invalid_argument("Pass buffer access cannot use ResourceUsage::Undefined");
    }
    if (is_write_call && !rhi::is_write_usage(usage)) {
        throw std::invalid_argument("Builder::write() requires a write ResourceUsage");
    }
    if (!is_write_call && rhi::is_write_usage(usage)) {
        throw std::invalid_argument("Builder::read() cannot use a write ResourceUsage");
    }

    auto& v    = impl_->require_buffer(buffer);
    auto& pass = impl_->passes[pass_index];

    bool merged_exact = false;
    for (auto& existing : pass.buffer_accesses) {
        if (existing.handle != buffer) continue;
        const auto merged = rhi::merge_compatible_read_usage(existing.usage, usage);
        if (!merged) {
            throw std::logic_error("Conflicting accesses to the same buffer within pass '" + pass.name + "'");
        }
        existing.usage = *merged;
        merged_exact   = true;
        break;
    }
    if (!merged_exact) {
        pass.buffer_accesses.push_back(BufferAccess{
            .handle   = buffer,
            .usage    = usage,
            .is_write = is_write_call,
        });
    }

    record_tracker_dependency(pass, v.tracker, pass_index, is_write_call);
    return buffer;
}

void FrameGraph::declare_color_attachment(std::uint32_t pass_index, std::uint32_t slot, ImageHandle image,
                                          rhi::ColorAttachmentOps ops, rhi::ImageSubresourceRange raw_range) {
    if (slot >= rhi::kMaxColorAttachments) {
        throw std::out_of_range("Color attachment slot exceeds kMaxColorAttachments");
    }
    auto& pass = impl_->passes[pass_index];
    if (pass.type != PassType::Graphics) {
        throw std::logic_error("Only Graphics passes may declare color attachments");
    }
    for (const auto& existing : pass.color_attachments) {
        if (existing.slot == slot) {
            throw std::logic_error("Duplicate color attachment slot in pass '" + pass.name + "'");
        }
    }

    const auto& v    = impl_->require_image(image);
    const auto range = impl_->normalize_range(v, raw_range);
    if (range.mip_level_count != 1 || range.array_layer_count != 1) {
        throw std::invalid_argument("Color attachment must target a single mip level and single array layer");
    }
    if (rhi::is_depth_format(v.desc.format)) {
        throw std::invalid_argument("Cannot bind a depth/stencil image as a color attachment");
    }

    const auto usage = (ops.load == rhi::LoadOp::Load)
                           ? rhi::ResourceUsage::ColorAttachmentReadWrite
                           : rhi::ResourceUsage::ColorAttachmentWrite;
    declare_image_access(pass_index, image, usage, range, true);
    pass.color_attachments.push_back(ColorAttachmentDecl{
        .slot   = slot,
        .handle = image,
        .ops    = ops,
        .range  = range,
    });
}

void FrameGraph::declare_depth_attachment(std::uint32_t pass_index, ImageHandle image,
                                          rhi::DepthAttachmentOps ops, rhi::ImageSubresourceRange raw_range,
                                          bool read_only) {
    auto& pass = impl_->passes[pass_index];
    if (pass.type != PassType::Graphics) {
        throw std::logic_error("Only Graphics passes may declare depth attachments");
    }
    if (pass.depth_attachment.has_value()) {
        throw std::logic_error("Duplicate depth attachment in pass '" + pass.name + "'");
    }

    const auto& v    = impl_->require_image(image);
    const auto range = impl_->normalize_range(v, raw_range);
    if (range.mip_level_count != 1 || range.array_layer_count != 1) {
        throw std::invalid_argument("Depth attachment must target a single mip level and single array layer");
    }
    if (!rhi::is_depth_format(v.desc.format)) {
        throw std::invalid_argument("Depth attachment requires a depth/stencil image format");
    }

    if (read_only) {
        declare_image_access(pass_index, image, rhi::ResourceUsage::DepthStencilReadOnly, range, false);
    } else {
        declare_image_access(pass_index, image, rhi::ResourceUsage::DepthStencilWrite, range, true);
    }
    pass.depth_attachment = DepthAttachmentDecl{
        .handle    = image,
        .ops       = ops,
        .range     = range,
        .read_only = read_only,
    };
}

void FrameGraph::set_pass_side_effect(std::uint32_t pass_index, bool value) {
    impl_->passes[pass_index].side_effect = value;
}

} // namespace vulchovy::render::fg
