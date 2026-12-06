#include "render/frame_graph/resources.h"
#include "frame_graph_internal.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace vulchovy::render::fg {

// ---------------------------------------------------------------------------
// Resources public API
// ---------------------------------------------------------------------------

rhi::Image& Resources::image(ImageHandle handle) const {
    return *image_ptr(handle);
}

std::shared_ptr<rhi::Image> Resources::image_ptr(ImageHandle handle) const {
    return graph_.resolve_image(pass_index_, handle);
}

const rhi::ImageView& Resources::sampled_view(ImageHandle handle,
                                              std::optional<rhi::ImageSubresourceRange> range) const {
    return *graph_.resolve_sampled_view(pass_index_, handle, range);
}

const rhi::ImageView& Resources::image_view(ImageHandle handle, const rhi::ImageViewDesc& desc) const {
    return *graph_.resolve_image_view(pass_index_, handle, desc);
}

rhi::Buffer& Resources::buffer(BufferHandle handle) const {
    return *buffer_ptr(handle);
}

std::shared_ptr<rhi::Buffer> Resources::buffer_ptr(BufferHandle handle) const {
    return graph_.resolve_buffer(pass_index_, handle);
}

const rhi::AttachmentFormats& Resources::attachment_formats() const noexcept {
    return graph_.resolve_attachment_formats(pass_index_);
}

// ---------------------------------------------------------------------------
// FrameGraph execute-time resolution with access validation
// ---------------------------------------------------------------------------

std::shared_ptr<rhi::Image> FrameGraph::resolve_image(std::uint32_t pass_index, ImageHandle handle) const {
    const auto& v    = impl_->require_image(handle);
    const auto& pass = impl_->passes[pass_index];

    const bool declared = std::any_of(pass.image_accesses.begin(), pass.image_accesses.end(),
                                      [&](const ImageAccess& acc) { return acc.handle == handle; });
    if (!declared) {
        throw std::logic_error("Pass '" + pass.name + "' accessed undeclared image '" + v.name + "'");
    }
    if (!v.physical_image) {
        throw std::logic_error("Image '" + v.name + "' has no backing rhi::Image (e.g. window backbuffer)");
    }
    return v.physical_image;
}

std::shared_ptr<rhi::ImageView> FrameGraph::resolve_sampled_view(
    std::uint32_t pass_index, ImageHandle handle, std::optional<rhi::ImageSubresourceRange> range_opt) const {
    auto image       = resolve_image(pass_index, handle);
    const auto& v    = impl_->images[handle.index];
    const auto range = impl_->normalize_range(v, range_opt.value_or(kAllSubresources));

    const rhi::ImageViewType view_type =
        (range.array_layer_count > 1) ? rhi::ImageViewType::D2Array : rhi::ImageViewType::D2;

    const rhi::ImageViewDesc desc{
        .type       = view_type,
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
    auto image = resolve_image(pass_index, handle);
    return impl_->pool.get_or_create_view(std::move(image), desc);
}

std::shared_ptr<rhi::Buffer> FrameGraph::resolve_buffer(std::uint32_t pass_index, BufferHandle handle) const {
    const auto& v    = impl_->require_buffer(handle);
    const auto& pass = impl_->passes[pass_index];

    const bool declared = std::any_of(pass.buffer_accesses.begin(), pass.buffer_accesses.end(),
                                      [&](const BufferAccess& acc) { return acc.handle == handle; });
    if (!declared) {
        throw std::logic_error("Pass '" + pass.name + "' accessed undeclared buffer '" + v.name + "'");
    }
    if (!v.physical_buffer) {
        throw std::logic_error("Buffer '" + v.name + "' has no backing rhi::Buffer");
    }
    return v.physical_buffer;
}

const rhi::AttachmentFormats& FrameGraph::resolve_attachment_formats(std::uint32_t pass_index) const noexcept {
    return impl_->passes[pass_index].attachment_formats;
}

} // namespace vulchovy::render::fg
