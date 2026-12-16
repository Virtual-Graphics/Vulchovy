#include "rhi/device.h"

#include <stdexcept>
#include <utility>

namespace vulchovy::rhi {

std::shared_ptr<ImageView> Device::create_default_image_view(std::shared_ptr<Image> image, ImageViewUsage kind) {
    if (!image || image->desc().dimension != ImageDimension::D2) {
        throw std::invalid_argument("A default image view requires a 2D image");
    }

    const auto& desc = image->desc();
    const auto format = desc.format;
    ImageAspect aspect = ImageAspect::Color;
    if (is_depth_format(format)) {
        aspect = (has_stencil_format(format) && kind == ImageViewUsage::DepthStencilAttachment)
                     ? ImageAspect::DepthStencil
                     : ImageAspect::Depth;
    }
    ImageViewDesc view_desc{ .kind = kind, .format = format, .aspect = aspect };
    const bool expose_all_layers = desc.cube_compatible || (kind == ImageViewUsage::Sampled && desc.array_layers > 1);
    view_desc.range = {
        .base_mip_level    = 0,
        .mip_level_count   = (kind == ImageViewUsage::Sampled) ? desc.mip_levels : 1u,
        .base_array_layer  = 0,
        .array_layer_count = expose_all_layers ? desc.array_layers : 1u,
    };
    if (desc.cube_compatible) {
        view_desc.type = ImageViewType::Cube;
    } else if (expose_all_layers) {
        view_desc.type = ImageViewType::D2Array;
    }
    return create_image_view(std::move(image), view_desc);
}

} // namespace vulchovy::rhi
