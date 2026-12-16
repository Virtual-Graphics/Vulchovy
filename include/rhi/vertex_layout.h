#pragma once

#include <cstdint>
#include <vector>

namespace vulchovy::rhi {

enum class VertexFormat { Float32x2, Float32x3, Float32x4, UNorm8x4 };

struct VertexBinding {
    std::uint32_t slot;
    std::uint32_t stride_bytes;
};

struct VertexAttribute {
    std::uint32_t location;
    std::uint32_t slot;
    VertexFormat format;
    std::uint32_t offset_bytes;
};

// Vertex input of a graphics pipeline. All bindings currently advance per vertex.
struct VertexLayout {
    std::vector<VertexBinding> bindings;
    std::vector<VertexAttribute> attributes;
};

} // namespace vulchovy::rhi
