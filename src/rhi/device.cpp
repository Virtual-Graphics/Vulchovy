#include "rhi/device.h"

#include <stdexcept>
#include <utility>

namespace vulchovy::rhi {

std::shared_ptr<ImageView> Device::create_default_image_view(std::shared_ptr<Image> image, ImageViewUsage kind) {
    if (!image || image->desc().dimension != ImageDimension::D2) {
        throw std::invalid_argument("A default image view requires a 2D image");
    }

    const auto format = image->desc().format;
    ImageAspect aspect = ImageAspect::Color;
    if (is_depth_format(format)) {
        aspect = (has_stencil_format(format) && kind == ImageViewUsage::DepthStencilAttachment)
                     ? ImageAspect::DepthStencil
                     : ImageAspect::Depth;
    }
    return create_image_view(std::move(image), { .kind = kind, .format = format, .aspect = aspect });
}

} // namespace vulchovy::rhi
