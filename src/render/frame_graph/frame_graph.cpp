#include "render/frame_graph/frame_graph.h"
#include "frame_graph_internal.h"

#include <stdexcept>
#include <utility>

namespace vulchovy::render::fg {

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
// FrameGraph lifecycle & import/export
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
    arena_.reset();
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

ImageHandle FrameGraph::import_image(std::string_view name, const PersistentImage& persistent,
                                     rhi::ResourceUsage final_usage) {
    if (!persistent) throw std::invalid_argument("Cannot import an empty PersistentImage");
    return import_image(name, persistent.image, persistent.last_usage, final_usage);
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
    v.desc            = BufferDesc{
        .size_bytes  = src.size_bytes,
        .memory      = src.memory,
        .extra_usage = src.usage,
    };

    const auto idx = static_cast<std::uint16_t>(impl_->buffers.size());
    impl_->buffers.push_back(std::move(v));
    return BufferHandle{ idx, impl_->generation };
}

void FrameGraph::export_image(ImageHandle image, PersistentImage& out_target, rhi::ResourceUsage final_usage) {
    if (impl_->compiled) throw std::logic_error("Cannot export resources after FrameGraph::compile()");
    auto& v = impl_->require_image(image);
    if (v.origin == ResourceOrigin::Backbuffer) {
        throw std::invalid_argument("Cannot export the window backbuffer");
    }
    v.export_target = &out_target;
    v.final_usage   = final_usage;
}

std::uint32_t FrameGraph::register_pass(PassType type, std::string_view name, const void* pass_data,
                                        void* fn_storage, ExecuteTrampoline trampoline) {
    if (impl_->compiled) throw std::logic_error("Cannot add passes after FrameGraph::compile()");
    const auto id = static_cast<std::uint32_t>(impl_->passes.size());
    PassNode node;
    node.id         = id;
    node.type       = type;
    node.name       = std::string(name);
    node.pass_data  = pass_data;
    node.fn_storage = fn_storage;
    node.trampoline = trampoline;
    impl_->passes.push_back(std::move(node));
    return id;
}

// ---------------------------------------------------------------------------
// Execute
// ---------------------------------------------------------------------------

void FrameGraph::execute(RenderContext& ctx) {
    if (!impl_->compiled) throw std::logic_error("FrameGraph::compile() must be called before execute()");

    auto& commands = ctx.commands();
    for (const std::uint32_t pass_id : impl_->compiled_passes) {
        const auto& pass = impl_->passes[pass_id];

        if (!pass.pre_image_barriers.empty() || !pass.pre_buffer_barriers.empty()) {
            commands.pipeline_barrier(rhi::BarrierBatch{
                .images  = pass.pre_image_barriers,
                .buffers = pass.pre_buffer_barriers,
            });
        }

        if (pass.type == PassType::Graphics) {
            commands.begin_rendering(pass.rendering_info);
        }

        const Resources resources(*this, pass_id);
        pass.trampoline(pass.fn_storage, pass.pass_data, resources, ctx);

        if (pass.type == PassType::Graphics) {
            commands.end_rendering();
        }
    }

    if (!impl_->epilogue_image_barriers.empty() || !impl_->epilogue_buffer_barriers.empty()) {
        commands.pipeline_barrier(rhi::BarrierBatch{
            .images  = impl_->epilogue_image_barriers,
            .buffers = impl_->epilogue_buffer_barriers,
        });
    }

    for (const auto& v : impl_->images) {
        if (v.live && v.export_target != nullptr && v.physical_image) {
            v.export_target->image      = v.physical_image;
            v.export_target->last_usage = v.final_usage;
        }
    }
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
