#pragma once

#include "render/culling.h"
#include "render/resources/mesh_data.h"
#include "rhi/buffer.h"
#include "rhi/vertex_layout.h"

#include <glm/glm.hpp>
#include <memory>
#include <vector>

namespace vulchovy::render {

struct MeshGPU {
    std::shared_ptr<rhi::Buffer> vertices;
    std::shared_ptr<rhi::Buffer> indices;
    std::uint32_t index_count = 0;
    std::vector<SubMesh> submeshes;
    std::vector<AABB> submesh_bounds;
    AABB local_bounds{};
};

// Returns the rhi::VertexLayout matching Vertex {position, normal, uv, tangent}.
rhi::VertexLayout mesh_vertex_layout();

} // namespace vulchovy::render
