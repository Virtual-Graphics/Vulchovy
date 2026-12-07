#include "render/frame_graph/frame_graph.h"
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
// FrameGraph::Impl helpers
// ---------------------------------------------------------------------------

VirtualImage& FrameGraph::Impl::require_image(ImageHandle handle) {
    if (!handle || handle.generation != generation || handle.index >= images.size()) {
        throw std::invalid_argument("Invalid or stale FrameGraph ImageHandle");
    }
    return images[handle.index];
}

const VirtualImage& FrameGraph::Impl::require_image(ImageHandle handle) const {
    if (!handle || handle.generation != generation || handle.index >= images.size()) {
        throw std::invalid_argument("Invalid or stale FrameGraph ImageHandle");
    }
    return images[handle.index];
}

VirtualBuffer& FrameGraph::Impl::require_buffer(BufferHandle handle) {
    if (!handle || handle.generation != generation || handle.index >= buffers.size()) {
        throw std::invalid_argument("Invalid or stale FrameGraph BufferHandle");
    }
    return buffers[handle.index];
}

const VirtualBuffer& FrameGraph::Impl::require_buffer(BufferHandle handle) const {
    if (!handle || handle.generation != generation || handle.index >= buffers.size()) {
        throw std::invalid_argument("Invalid or stale FrameGraph BufferHandle");
    }
    return buffers[handle.index];
}

rhi::ImageSubresourceRange FrameGraph::Impl::normalize_range(const VirtualImage& img,
                                                             rhi::ImageSubresourceRange range) const {
    if (range.base_mip_level >= img.desc.mip_levels || range.base_array_layer >= img.desc.array_layers) {
        throw std::out_of_range("ImageSubresourceRange base mip or layer out of bounds");
    }
    if (range.mip_level_count == kRemainingMipLevels) {
        range.mip_level_count = img.desc.mip_levels - range.base_mip_level;
    }
    if (range.array_layer_count == kRemainingArrayLayers) {
        range.array_layer_count = img.desc.array_layers - range.base_array_layer;
    }
    if (range.mip_level_count == 0 || range.array_layer_count == 0 ||
        range.mip_level_count > img.desc.mip_levels - range.base_mip_level ||
        range.array_layer_count > img.desc.array_layers - range.base_array_layer) {
        throw std::out_of_range("ImageSubresourceRange count out of bounds");
    }
    return range;
}

// ---------------------------------------------------------------------------
// Builder / GraphicsBuilder
// ---------------------------------------------------------------------------

ImageHandle Builder::create_image(std::string_view name, const ImageDesc& desc) {
    return graph_.create_image_internal(name, desc);
}

BufferHandle Builder::create_buffer(std::string_view name, const BufferDesc& desc) {
    return graph_.create_buffer_internal(name, desc);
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
// Resources
// ---------------------------------------------------------------------------

rhi::Image& Resources::image(ImageHandle handle) const { return *image_ptr(handle); }
std::shared_ptr<rhi::Image> Resources::image_ptr(ImageHandle handle) const { return graph_.resolve_image(pass_index_, handle); }

const rhi::ImageView& Resources::sampled_view(ImageHandle handle,
                                              std::optional<rhi::ImageSubresourceRange> range) const {
    return *graph_.resolve_sampled_view(pass_index_, handle, range);
}

const rhi::ImageView& Resources::image_view(ImageHandle handle, const rhi::ImageViewDesc& desc) const {
    return *graph_.resolve_image_view(pass_index_, handle, desc);
}

rhi::Buffer& Resources::buffer(BufferHandle handle) const { return *buffer_ptr(handle); }
std::shared_ptr<rhi::Buffer> Resources::buffer_ptr(BufferHandle handle) const { return graph_.resolve_buffer(pass_index_, handle); }
const rhi::AttachmentFormats& Resources::attachment_formats() const noexcept { return graph_.resolve_attachment_formats(pass_index_); }

// ---------------------------------------------------------------------------
// FrameGraph lifecycle, import & setup hooks
// ---------------------------------------------------------------------------

FrameGraph::FrameGraph(TransientPool& pool) : impl_(std::make_unique<Impl>(pool)) {}
FrameGraph::~FrameGraph() = default;

void FrameGraph::reset() {
    impl_->images.clear();
    impl_->buffers.clear();
    impl_->passes.clear();
    impl_->compiled_passes.clear();
    impl_->epilogue_image_barriers.clear();
    impl_->epilogue_buffer_barriers.clear();
    impl_->compiled = false;
    ++impl_->generation;
    if (impl_->generation == 0) impl_->generation = 1;
}

ImageHandle FrameGraph::import_image(std::string_view name, std::shared_ptr<rhi::Image> image,
                                     rhi::ResourceUsage initial_usage, rhi::ResourceUsage final_usage) {
    if (impl_->compiled) throw std::logic_error("Cannot import resources after FrameGraph::compile()");
    if (!image) throw std::invalid_argument("Cannot import a null rhi::Image");
    if (impl_->images.size() >= kInvalidResourceIndex) throw std::runtime_error("FrameGraph image limit exceeded");

    const auto& src = image->desc();
    VirtualImage v;
    v.name           = std::string(name);
    v.origin         = ResourceOrigin::Imported;
    v.initial_usage  = initial_usage;
    v.final_usage    = final_usage;
    v.physical_image = std::move(image);
    v.desc           = ImageDesc{
        .dimension       = src.dimension,
        .format          = src.format,
        .extent          = src.extent,
        .mip_levels      = src.mip_levels,
        .array_layers    = src.array_layers,
        .samples         = src.samples,
        .cube_compatible = src.cube_compatible,
        .extra_usage     = src.usage,
    };
    v.subresources.resize(v.subresource_count());

    const auto idx = static_cast<std::uint16_t>(impl_->images.size());
    impl_->images.push_back(std::move(v));
    return ImageHandle{ idx, impl_->generation };
}

BackbufferHandles FrameGraph::import_backbuffer(std::string_view name, std::uint32_t width, std::uint32_t height) {
    if (impl_->compiled) throw std::logic_error("Cannot import backbuffer after FrameGraph::compile()");
    if (width == 0 || height == 0) throw std::invalid_argument("Backbuffer extent must be non-zero");

    auto add_bb = [&](std::string suffix, rhi::ImageFormat format, bool is_depth) -> ImageHandle {
        VirtualImage v;
        v.name                = std::string(name) + suffix;
        v.origin              = ResourceOrigin::Backbuffer;
        v.is_backbuffer_depth = is_depth;
        v.desc                = ImageDesc{
            .dimension = rhi::ImageDimension::D2,
            .format    = format,
            .extent    = { width, height, 1 },
        };
        v.subresources.resize(1);
        const auto idx = static_cast<std::uint16_t>(impl_->images.size());
        impl_->images.push_back(std::move(v));
        return ImageHandle{ idx, impl_->generation };
    };

    return BackbufferHandles{
        .color = add_bb(".color", rhi::ImageFormat::RGBA8UNorm, false),
        .depth = add_bb(".depth", rhi::ImageFormat::D24UNormS8UInt, true),
    };
}

BufferHandle FrameGraph::import_buffer(std::string_view name, std::shared_ptr<rhi::Buffer> buffer,
                                       rhi::ResourceUsage initial_usage, rhi::ResourceUsage final_usage) {
    if (impl_->compiled) throw std::logic_error("Cannot import resources after FrameGraph::compile()");
    if (!buffer) throw std::invalid_argument("Cannot import a null rhi::Buffer");
    if (impl_->buffers.size() >= kInvalidResourceIndex) throw std::runtime_error("FrameGraph buffer limit exceeded");

    const auto& src = buffer->desc();
    VirtualBuffer v;
    v.name            = std::string(name);
    v.origin          = ResourceOrigin::Imported;
    v.initial_usage   = initial_usage;
    v.final_usage     = final_usage;
    v.physical_buffer = std::move(buffer);
    v.desc            = BufferDesc{ .size_bytes = src.size_bytes, .memory = src.memory, .extra_usage = src.usage };

    const auto idx = static_cast<std::uint16_t>(impl_->buffers.size());
    impl_->buffers.push_back(std::move(v));
    return BufferHandle{ idx, impl_->generation };
}

std::uint32_t FrameGraph::register_pass(bool is_graphics, std::string_view name, std::unique_ptr<PassCallback> callback) {
    if (impl_->compiled) throw std::logic_error("Cannot add passes after FrameGraph::compile()");
    const auto id = static_cast<std::uint32_t>(impl_->passes.size());
    PassNode node;
    node.id          = id;
    node.is_graphics = is_graphics;
    node.name        = std::string(name);
    node.callback    = std::move(callback);
    impl_->passes.push_back(std::move(node));
    return id;
}

ImageHandle FrameGraph::create_image_internal(std::string_view name, const ImageDesc& desc) {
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

BufferHandle FrameGraph::create_buffer_internal(std::string_view name, const BufferDesc& desc) {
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
    if (usage == rhi::ResourceUsage::Undefined) throw std::invalid_argument("Pass access cannot use ResourceUsage::Undefined");
    if (is_write_call && !rhi::is_write_usage(usage)) throw std::invalid_argument("Builder::write() requires a write ResourceUsage");
    if (!is_write_call && rhi::is_write_usage(usage)) throw std::invalid_argument("Builder::read() cannot use a write ResourceUsage");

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
        pass.image_accesses.push_back(ImageAccess{ image, usage, range, is_write_call });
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
    if (usage == rhi::ResourceUsage::Undefined) throw std::invalid_argument("Pass buffer access cannot use ResourceUsage::Undefined");
    if (is_write_call && !rhi::is_write_usage(usage)) throw std::invalid_argument("Builder::write() requires a write ResourceUsage");
    if (!is_write_call && rhi::is_write_usage(usage)) throw std::invalid_argument("Builder::read() cannot use a write ResourceUsage");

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
        pass.buffer_accesses.push_back(BufferAccess{ buffer, usage, is_write_call });
    }

    record_tracker_dependency(pass, v.tracker, pass_index, is_write_call);
    return buffer;
}

void FrameGraph::declare_color_attachment(std::uint32_t pass_index, std::uint32_t slot, ImageHandle image,
                                          rhi::ColorAttachmentOps ops, rhi::ImageSubresourceRange raw_range) {
    if (slot >= rhi::kMaxColorAttachments) throw std::out_of_range("Color attachment slot exceeds kMaxColorAttachments");
    auto& pass = impl_->passes[pass_index];
    if (!pass.is_graphics) throw std::logic_error("Only Graphics passes may declare color attachments");
    for (const auto& existing : pass.color_attachments) {
        if (existing.slot == slot) throw std::logic_error("Duplicate color attachment slot in pass '" + pass.name + "'");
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
    pass.color_attachments.push_back(ColorAttachmentDecl{ slot, image, ops, range });
}

void FrameGraph::declare_depth_attachment(std::uint32_t pass_index, ImageHandle image,
                                          rhi::DepthAttachmentOps ops, rhi::ImageSubresourceRange raw_range,
                                          bool read_only) {
    auto& pass = impl_->passes[pass_index];
    if (!pass.is_graphics) throw std::logic_error("Only Graphics passes may declare depth attachments");
    if (pass.depth_attachment.has_value()) throw std::logic_error("Duplicate depth attachment in pass '" + pass.name + "'");

    const auto& v    = impl_->require_image(image);
    const auto range = impl_->normalize_range(v, raw_range);
    if (range.mip_level_count != 1 || range.array_layer_count != 1) {
        throw std::invalid_argument("Depth attachment must target a single mip level and single array layer");
    }
    if (!rhi::is_depth_format(v.desc.format)) {
        throw std::invalid_argument("Depth attachment requires a depth/stencil image format");
    }

    declare_image_access(pass_index, image,
                         read_only ? rhi::ResourceUsage::DepthStencilReadOnly : rhi::ResourceUsage::DepthStencilWrite,
                         range, !read_only);
    pass.depth_attachment = DepthAttachmentDecl{ image, ops, range, read_only };
}

void FrameGraph::set_pass_side_effect(std::uint32_t pass_index, bool value) {
    impl_->passes[pass_index].side_effect = value;
}

// ---------------------------------------------------------------------------
// Execute & Resource Resolution
// ---------------------------------------------------------------------------

void FrameGraph::execute(RenderContext& ctx) {
    if (!impl_->compiled) throw std::logic_error("FrameGraph::compile() must be called before execute()");

    auto& commands = ctx.commands();
    for (const std::uint32_t pass_id : impl_->compiled_passes) {
        const auto& pass = impl_->passes[pass_id];

        if (!pass.pre_image_barriers.empty() || !pass.pre_buffer_barriers.empty()) {
            commands.pipeline_barrier(rhi::BarrierBatch{ pass.pre_image_barriers, pass.pre_buffer_barriers });
        }
        if (pass.is_graphics) commands.begin_rendering(pass.rendering_info);

        const Resources resources(*this, pass_id);
        pass.callback->invoke(resources, ctx);

        if (pass.is_graphics) commands.end_rendering();
    }

    if (!impl_->epilogue_image_barriers.empty() || !impl_->epilogue_buffer_barriers.empty()) {
        commands.pipeline_barrier(rhi::BarrierBatch{ impl_->epilogue_image_barriers, impl_->epilogue_buffer_barriers });
    }
}

std::shared_ptr<rhi::Image> FrameGraph::resolve_image(std::uint32_t pass_index, ImageHandle handle) const {
    const auto& v    = impl_->require_image(handle);
    const auto& pass = impl_->passes[pass_index];
    const bool declared = std::any_of(pass.image_accesses.begin(), pass.image_accesses.end(),
                                      [&](const ImageAccess& acc) { return acc.handle == handle; });
    if (!declared) throw std::logic_error("Pass '" + pass.name + "' accessed undeclared image '" + v.name + "'");
    if (!v.physical_image) throw std::logic_error("Image '" + v.name + "' has no backing rhi::Image");
    return v.physical_image;
}

std::shared_ptr<rhi::ImageView> FrameGraph::resolve_sampled_view(
    std::uint32_t pass_index, ImageHandle handle, std::optional<rhi::ImageSubresourceRange> range_opt) const {
    auto image       = resolve_image(pass_index, handle);
    const auto& v    = impl_->images[handle.index];
    const auto range = impl_->normalize_range(v, range_opt.value_or(kAllSubresources));

    const rhi::ImageViewDesc desc{
        .type       = range.array_layer_count > 1 ? rhi::ImageViewType::D2Array : rhi::ImageViewType::D2,
        .kind       = rhi::ImageViewUsage::Sampled,
        .format     = v.desc.format,
        .aspect     = rhi::is_depth_format(v.desc.format) ? rhi::ImageAspect::Depth : rhi::ImageAspect::Color,
        .range      = range,
        .debug_name = v.name + ".sampled",
    };
    return impl_->pool.get_or_create_view(std::move(image), desc);
}

std::shared_ptr<rhi::ImageView> FrameGraph::resolve_image_view(
    std::uint32_t pass_index, ImageHandle handle, const rhi::ImageViewDesc& desc) const {
    return impl_->pool.get_or_create_view(resolve_image(pass_index, handle), desc);
}

std::shared_ptr<rhi::Buffer> FrameGraph::resolve_buffer(std::uint32_t pass_index, BufferHandle handle) const {
    const auto& v    = impl_->require_buffer(handle);
    const auto& pass = impl_->passes[pass_index];
    const bool declared = std::any_of(pass.buffer_accesses.begin(), pass.buffer_accesses.end(),
                                      [&](const BufferAccess& acc) { return acc.handle == handle; });
    if (!declared) throw std::logic_error("Pass '" + pass.name + "' accessed undeclared buffer '" + v.name + "'");
    if (!v.physical_buffer) throw std::logic_error("Buffer '" + v.name + "' has no backing rhi::Buffer");
    return v.physical_buffer;
}

const rhi::AttachmentFormats& FrameGraph::resolve_attachment_formats(std::uint32_t pass_index) const noexcept {
    return impl_->passes[pass_index].attachment_formats;
}

// ---------------------------------------------------------------------------
// Introspection
// ---------------------------------------------------------------------------

std::size_t FrameGraph::pass_count() const noexcept { return impl_->passes.size(); }
std::size_t FrameGraph::live_pass_count() const noexcept { return impl_->compiled_passes.size(); }

bool FrameGraph::is_pass_live(std::string_view name) const noexcept {
    for (const auto& pass : impl_->passes) {
        if (pass.name == name) return pass.live;
    }
    return false;
}

} // namespace vulchovy::render::fg
