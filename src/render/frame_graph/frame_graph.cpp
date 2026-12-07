#include "render/frame_graph/frame_graph.h"
#include "compiler.h"

#include <algorithm>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace vulchovy::render::fg {

// ---------------------------------------------------------------------------
// Resources (direct access to FrameGraph, zero forwarding boilerplate)
// ---------------------------------------------------------------------------

rhi::Image& Resources::image(ImageHandle handle) const { return *image_ptr(handle); }

std::shared_ptr<rhi::Image> Resources::image_ptr(ImageHandle handle) const {
    const auto& v    = graph_.require_image(handle);
    const auto& pass = graph_.passes_[pass_index_];
    const bool ok    = std::any_of(pass.image_accesses.begin(), pass.image_accesses.end(),
                                   [&](const auto& a) { return a.handle == handle; });
    if (!ok) throw std::logic_error("Pass '" + pass.name + "' accessed undeclared image '" + v.name + "'");
    if (!v.physical) throw std::logic_error("Image '" + v.name + "' has no backing rhi::Image");
    return v.physical;
}

const rhi::ImageView& Resources::sampled_view(ImageHandle handle,
                                              std::optional<rhi::ImageSubresourceRange> range_opt) const {
    auto img         = image_ptr(handle);
    const auto& v    = graph_.images_[handle.index];
    const auto range = graph_.normalize_range(v, range_opt.value_or(kAllSubresources));

    const rhi::ImageViewDesc desc{
        .type       = range.array_layer_count > 1 ? rhi::ImageViewType::D2Array : rhi::ImageViewType::D2,
        .kind       = rhi::ImageViewUsage::Sampled,
        .format     = v.desc.format,
        .aspect     = rhi::is_depth_format(v.desc.format) ? rhi::ImageAspect::Depth : rhi::ImageAspect::Color,
        .range      = range,
        .debug_name = v.name + ".sampled",
    };
    return *graph_.pool_.get_or_create_view(std::move(img), desc);
}

const rhi::ImageView& Resources::image_view(ImageHandle handle, const rhi::ImageViewDesc& desc) const {
    return *graph_.pool_.get_or_create_view(image_ptr(handle), desc);
}

rhi::Buffer& Resources::buffer(BufferHandle handle) const { return *buffer_ptr(handle); }

std::shared_ptr<rhi::Buffer> Resources::buffer_ptr(BufferHandle handle) const {
    const auto& v    = graph_.require_buffer(handle);
    const auto& pass = graph_.passes_[pass_index_];
    const bool ok    = std::any_of(pass.buffer_accesses.begin(), pass.buffer_accesses.end(),
                                   [&](const auto& a) { return a.handle == handle; });
    if (!ok) throw std::logic_error("Pass '" + pass.name + "' accessed undeclared buffer '" + v.name + "'");
    if (!v.physical) throw std::logic_error("Buffer '" + v.name + "' has no backing rhi::Buffer");
    return v.physical;
}

const rhi::AttachmentFormats& Resources::attachment_formats() const noexcept {
    return graph_.passes_[pass_index_].attachment_formats;
}

// ---------------------------------------------------------------------------
// FrameGraph
// ---------------------------------------------------------------------------

void FrameGraph::reset() {
    images_.clear();
    buffers_.clear();
    passes_.clear();
    compiled_passes_.clear();
    epilogue_image_barriers_.clear();
    epilogue_buffer_barriers_.clear();
    compiled_ = false;
    if (++generation_ == 0) generation_ = 1;
}

ImageHandle FrameGraph::import_image(std::string_view name, std::shared_ptr<rhi::Image> image,
                                     rhi::ResourceUsage initial_usage, rhi::ResourceUsage final_usage) {
    if (compiled_) throw std::logic_error("Cannot import resources after FrameGraph::compile()");
    if (!image) throw std::invalid_argument("Cannot import a null rhi::Image");

    const auto& s = image->desc();
    const auto idx = static_cast<std::uint16_t>(images_.size());
    images_.push_back(detail::VirtualImage{
        .name          = std::string(name),
        .desc          = { s.dimension, s.format, s.extent, s.mip_levels, s.array_layers, s.samples, s.cube_compatible, s.usage },
        .origin        = detail::ResourceOrigin::Imported,
        .initial_usage = initial_usage,
        .final_usage   = final_usage,
        .physical      = std::move(image),
    });
    return ImageHandle{ idx, generation_ };
}

BackbufferHandles FrameGraph::import_backbuffer(std::string_view name, std::uint32_t width, std::uint32_t height) {
    if (compiled_) throw std::logic_error("Cannot import backbuffer after FrameGraph::compile()");
    if (width == 0 || height == 0) throw std::invalid_argument("Backbuffer extent must be non-zero");

    auto add_bb = [&](std::string suffix, rhi::ImageFormat fmt) -> ImageHandle {
        const auto idx = static_cast<std::uint16_t>(images_.size());
        images_.push_back(detail::VirtualImage{
            .name   = std::string(name) + suffix,
            .desc   = { .format = fmt, .extent = { width, height, 1 } },
            .origin = detail::ResourceOrigin::Backbuffer,
        });
        return ImageHandle{ idx, generation_ };
    };
    return { add_bb(".color", rhi::ImageFormat::RGBA8UNorm), add_bb(".depth", rhi::ImageFormat::D24UNormS8UInt) };
}

BufferHandle FrameGraph::import_buffer(std::string_view name, std::shared_ptr<rhi::Buffer> buffer,
                                       rhi::ResourceUsage initial_usage, rhi::ResourceUsage final_usage) {
    if (compiled_) throw std::logic_error("Cannot import resources after FrameGraph::compile()");
    if (!buffer) throw std::invalid_argument("Cannot import a null rhi::Buffer");

    const auto& s  = buffer->desc();
    const auto idx = static_cast<std::uint16_t>(buffers_.size());
    buffers_.push_back(detail::VirtualBuffer{
        .name          = std::string(name),
        .desc          = { s.size_bytes, s.memory, s.usage },
        .origin        = detail::ResourceOrigin::Imported,
        .initial_usage = initial_usage,
        .final_usage   = final_usage,
        .physical      = std::move(buffer),
    });
    return BufferHandle{ idx, generation_ };
}

std::uint32_t FrameGraph::register_pass(bool is_graphics, std::string_view name,
                                        std::unique_ptr<detail::PassCallback> callback) {
    if (compiled_) throw std::logic_error("Cannot add passes after FrameGraph::compile()");
    const auto id = static_cast<std::uint32_t>(passes_.size());
    passes_.push_back(detail::PassNode{ .id = id, .is_graphics = is_graphics, .name = std::string(name), .callback = std::move(callback) });
    return id;
}

void FrameGraph::compile() {
    if (compiled_) throw std::logic_error("FrameGraph::compile() has already been called");
    Compiler(*this).compile();
    compiled_ = true;
}

void FrameGraph::execute(RenderContext& ctx) {
    if (!compiled_) throw std::logic_error("FrameGraph::compile() must be called before execute()");

    auto& cmd = ctx.commands();
    for (const std::uint32_t id : compiled_passes_) {
        const auto& pass = passes_[id];
        if (!pass.pre_image_barriers.empty() || !pass.pre_buffer_barriers.empty()) {
            cmd.pipeline_barrier({ pass.pre_image_barriers, pass.pre_buffer_barriers });
        }
        if (pass.is_graphics) cmd.begin_rendering(pass.rendering_info);

        const Resources resources(*this, id);
        pass.callback->invoke(resources, ctx);

        if (pass.is_graphics) cmd.end_rendering();
    }

    if (!epilogue_image_barriers_.empty() || !epilogue_buffer_barriers_.empty()) {
        cmd.pipeline_barrier({ epilogue_image_barriers_, epilogue_buffer_barriers_ });
    }
}

bool FrameGraph::is_pass_live(std::string_view name) const noexcept {
    for (const auto& p : passes_) {
        if (p.name == name) return p.live;
    }
    return false;
}

detail::VirtualImage& FrameGraph::require_image(ImageHandle h) {
    if (!h || h.generation != generation_ || h.index >= images_.size()) throw std::invalid_argument("Invalid ImageHandle");
    return images_[h.index];
}

const detail::VirtualImage& FrameGraph::require_image(ImageHandle h) const {
    if (!h || h.generation != generation_ || h.index >= images_.size()) throw std::invalid_argument("Invalid ImageHandle");
    return images_[h.index];
}

detail::VirtualBuffer& FrameGraph::require_buffer(BufferHandle h) {
    if (!h || h.generation != generation_ || h.index >= buffers_.size()) throw std::invalid_argument("Invalid BufferHandle");
    return buffers_[h.index];
}

const detail::VirtualBuffer& FrameGraph::require_buffer(BufferHandle h) const {
    if (!h || h.generation != generation_ || h.index >= buffers_.size()) throw std::invalid_argument("Invalid BufferHandle");
    return buffers_[h.index];
}

rhi::ImageSubresourceRange FrameGraph::normalize_range(const detail::VirtualImage& img,
                                                       rhi::ImageSubresourceRange r) const {
    if (r.base_mip_level >= img.desc.mip_levels || r.base_array_layer >= img.desc.array_layers) {
        throw std::out_of_range("ImageSubresourceRange base out of bounds");
    }
    if (r.mip_level_count == kRemainingMipLevels) r.mip_level_count = img.desc.mip_levels - r.base_mip_level;
    if (r.array_layer_count == kRemainingArrayLayers) r.array_layer_count = img.desc.array_layers - r.base_array_layer;
    if (r.mip_level_count == 0 || r.array_layer_count == 0 ||
        r.mip_level_count > img.desc.mip_levels - r.base_mip_level ||
        r.array_layer_count > img.desc.array_layers - r.base_array_layer) {
        throw std::out_of_range("ImageSubresourceRange count out of bounds");
    }
    return r;
}

std::string FrameGraph::dump_graphviz() const {
    std::ostringstream oss;
    oss << "digraph FrameGraph {\n  rankdir=LR;\n";
    for (const auto& p : passes_) {
        oss << "  pass_" << p.id << " [shape=box" << (p.live ? "" : ", style=dashed")
            << ", label=\"" << p.name << (p.live ? "" : " (CULLED)") << "\"];\n";
    }
    for (std::size_t i = 0; i < images_.size(); ++i) {
        const auto& img = images_[i];
        oss << "  img_" << i << " [shape=ellipse, label=\"" << img.name << " ("
            << img.desc.extent.width << "x" << img.desc.extent.height << ")\"];\n";
    }
    for (std::size_t i = 0; i < buffers_.size(); ++i) {
        oss << "  buf_" << i << " [shape=note, label=\"" << buffers_[i].name << "\"];\n";
    }
    for (const auto& p : passes_) {
        for (const auto& a : p.image_accesses) {
            if (a.is_write) oss << "  pass_" << p.id << " -> img_" << a.handle.index << ";\n";
            else            oss << "  img_" << a.handle.index << " -> pass_" << p.id << ";\n";
        }
        for (const auto& a : p.buffer_accesses) {
            if (a.is_write) oss << "  pass_" << p.id << " -> buf_" << a.handle.index << ";\n";
            else            oss << "  buf_" << a.handle.index << " -> pass_" << p.id << ";\n";
        }
    }
    oss << "}\n";
    return oss.str();
}

} // namespace vulchovy::render::fg
