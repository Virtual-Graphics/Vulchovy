#include "render/frame_graph/resources.h"
#include "render/frame_graph/frame_graph.h"
#include "rhi/log.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace vulchovy::render::fg {

rhi::Image& Resources::image(ImageHandle handle) const { return *image_ptr(handle); }

std::shared_ptr<rhi::Image> Resources::image_ptr(ImageHandle handle) const {
    const auto& v    = graph_.require_image(handle);
    const auto& pass = graph_.passes_[pass_index_];
    const bool ok    = std::any_of(pass.image_accesses.begin(), pass.image_accesses.end(),
                                   [&](const auto& a) { return a.handle == handle; });
    if (!ok) {
        rhi::log::error("[Frame Graph][Resources]\tPass '{}' accessed undeclared image '{}'", pass.name, v.name);
        throw std::logic_error("Pass '" + pass.name + "' accessed undeclared image '" + v.name + "'");
    }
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
    if (!ok) {
        rhi::log::error("[Frame Graph][Resources]\tPass '{}' accessed undeclared buffer '{}'", pass.name, v.name);
        throw std::logic_error("Pass '" + pass.name + "' accessed undeclared buffer '" + v.name + "'");
    }
    if (!v.physical) throw std::logic_error("Buffer '" + v.name + "' has no backing rhi::Buffer");
    return v.physical;
}

const rhi::AttachmentFormats& Resources::attachment_formats() const noexcept {
    return graph_.passes_[pass_index_].attachment_formats;
}

} // namespace vulchovy::render::fg
