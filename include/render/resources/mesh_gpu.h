#pragma once

#include "rhi/buffer.h"
#include "rhi/vertex_layout.h"

#include <memory>

namespace vulchovy::render {

struct MeshGPU {
    std::shared_ptr<rhi::Buffer> vertices;
    std::shared_ptr<rhi::Buffer> indices;
    std::uint32_t index_count = 0;
};

// Returns the rhi::VertexLayout matching the Vertex struct {position, normal}.
rhi::VertexLayout mesh_vertex_layout();

} // namespace vulchovy::render
