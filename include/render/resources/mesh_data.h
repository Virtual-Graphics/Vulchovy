#pragma once

#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

namespace vulchovy::render {

struct Vertex {
    glm::vec3 position{ 0.0f };
    glm::vec3 normal{ 0.0f, 1.0f, 0.0f };
    glm::vec2 uv{ 0.0f };
    glm::vec4 tangent{ 1.0f, 0.0f, 0.0f, 1.0f }; // xyz = tangent, w = handedness (+1 / -1)
};

struct SubMesh {
    std::uint32_t index_offset_  = 0;
    std::uint32_t index_count_   = 0;
    std::uint32_t material_slot_ = 0;

    bool operator==(const SubMesh&) const = default;
};

class MeshData {
public:
    std::vector<Vertex> vertices_;
    std::vector<std::uint32_t> indices_;
    std::vector<SubMesh> submeshes_;
    glm::vec3 bounds_min_{ 0.0f };
    glm::vec3 bounds_max_{ 0.0f };
};

} // namespace vulchovy::render
