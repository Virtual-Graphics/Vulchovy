#include "render/frame_graph/frame_graph.h"
#include "compiler.h"

#include <algorithm>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace vulchovy::render::fg {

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

    const auto& s  = image->desc();
    const auto idx = static_cast<std::uint16_t>(images_.size());
    images_.push_back(detail::VirtualImage{
        .name = std::string(name),
        .desc = {
            .dimension       = s.dimension,
            .format          = s.format,
            .extent          = s.extent,
            .mip_levels      = s.mip_levels,
            .array_layers    = s.array_layers,
            .samples         = s.samples,
            .cube_compatible = s.cube_compatible,
            .extra_usage     = s.usage,
        },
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
        .name = std::string(name),
        .desc = {
            .size_bytes  = s.size_bytes,
            .memory      = s.memory,
            .extra_usage = s.usage,
        },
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
    passes_.push_back(detail::PassNode{
        .id          = id,
        .is_graphics = is_graphics,
        .name        = std::string(name),
        .callback    = std::move(callback),
    });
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
