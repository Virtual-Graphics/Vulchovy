#include "render/resources/mesh_gpu.h"

#include "render/resources/mesh_data.h"

#include <cstddef>

namespace vulchovy::render {

rhi::VertexLayout mesh_vertex_layout() {
    return {
        .bindings = { { 0, sizeof(Vertex) } },
        .attributes = {
            { 0, 0, rhi::VertexFormat::Float32x3, offsetof(Vertex, position) },
            { 1, 0, rhi::VertexFormat::Float32x3, offsetof(Vertex, normal) },
            { 2, 0, rhi::VertexFormat::Float32x2, offsetof(Vertex, uv) },
            { 3, 0, rhi::VertexFormat::Float32x4, offsetof(Vertex, tangent) },
        },
    };
}

} // namespace vulchovy::render
