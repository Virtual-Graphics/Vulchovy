#pragma once

#include <optional>

namespace vulchovy::rhi {

class Device;

enum class Filter { Nearest, Linear };
enum class MipmapFilter { Nearest, Linear };
enum class AddressMode { Repeat, MirroredRepeat, ClampToEdge, ClampToBorder };
enum class CompareOp { Never, Less, Equal, LessEqual, Greater, NotEqual, GreaterEqual, Always };
enum class BorderColor { TransparentBlack, OpaqueBlack, OpaqueWhite };

struct SamplerDesc {
    Filter min_filter = Filter::Linear;
    Filter mag_filter = Filter::Linear;
    MipmapFilter mip_filter = MipmapFilter::Linear;
    AddressMode address_u = AddressMode::Repeat;
    AddressMode address_v = AddressMode::Repeat;
    AddressMode address_w = AddressMode::Repeat;
    float min_lod = 0.0f;
    float max_lod = 1000.0f;
    float lod_bias = 0.0f;
    float max_anisotropy = 1.0f;
    std::optional<CompareOp> compare;
    BorderColor border_color = BorderColor::TransparentBlack;
};

class Sampler {
public:
    virtual ~Sampler() = default;
    virtual const SamplerDesc& desc() const noexcept = 0;
    virtual const Device& device() const noexcept = 0;
};

} // namespace vulchovy::rhi
