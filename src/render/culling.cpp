#include "render/culling.h"

#include <cmath>

namespace vulchovy::render {
namespace {

glm::vec4 normalize_plane(const glm::vec4& plane) noexcept {
    const float len = std::sqrt(plane.x * plane.x + plane.y * plane.y + plane.z * plane.z);
    if (len <= 0.0f || !std::isfinite(len)) {
        // Degenerate plane: treat everything as inside so invalid matrices never silently cull the scene.
        return glm::vec4{ 0.0f, 0.0f, 0.0f, 1.0f };
    }
    return plane / len;
}

} // namespace

AABB AABB::transformed(const glm::mat4& m) const noexcept {
    const glm::vec3 c = center();
    const glm::vec3 e = extents();

    const glm::vec3 world_center = glm::vec3(m * glm::vec4(c, 1.0f));
    const glm::vec3 world_extents{
        std::abs(m[0][0]) * e.x + std::abs(m[1][0]) * e.y + std::abs(m[2][0]) * e.z,
        std::abs(m[0][1]) * e.x + std::abs(m[1][1]) * e.y + std::abs(m[2][1]) * e.z,
        std::abs(m[0][2]) * e.x + std::abs(m[1][2]) * e.y + std::abs(m[2][2]) * e.z,
    };

    return AABB{ world_center - world_extents, world_center + world_extents };
}

Frustum Frustum::from_view_projection(const glm::mat4& vp) noexcept {
    const glm::vec4 row0{ vp[0][0], vp[1][0], vp[2][0], vp[3][0] };
    const glm::vec4 row1{ vp[0][1], vp[1][1], vp[2][1], vp[3][1] };
    const glm::vec4 row2{ vp[0][2], vp[1][2], vp[2][2], vp[3][2] };
    const glm::vec4 row3{ vp[0][3], vp[1][3], vp[2][3], vp[3][3] };

    Frustum frustum;
    frustum.planes[0] = normalize_plane(row3 + row0); // Left
    frustum.planes[1] = normalize_plane(row3 - row0); // Right
    frustum.planes[2] = normalize_plane(row3 + row1); // Bottom
    frustum.planes[3] = normalize_plane(row3 - row1); // Top
    frustum.planes[4] = normalize_plane(row3 + row2); // Near
    frustum.planes[5] = normalize_plane(row3 - row2); // Far
    return frustum;
}

bool Frustum::intersects(const AABB& box) const noexcept {
    const glm::vec3 c = box.center();
    const glm::vec3 e = box.extents();

    for (const auto& p : planes) {
        const float dist   = p.x * c.x + p.y * c.y + p.z * c.z + p.w;
        const float radius = std::abs(p.x) * e.x + std::abs(p.y) * e.y + std::abs(p.z) * e.z;
        if (dist + radius < 0.0f) {
            return false;
        }
    }
    return true;
}

} // namespace vulchovy::render
