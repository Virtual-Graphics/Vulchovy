#pragma once

#include <array>
#include <glm/glm.hpp>

namespace vulchovy::render {

struct AABB {
    glm::vec3 min{ 0.0f };
    glm::vec3 max{ 0.0f };

    [[nodiscard]] glm::vec3 center() const noexcept { return 0.5f * (min + max); }
    [[nodiscard]] glm::vec3 extents() const noexcept { return 0.5f * (max - min); }
    [[nodiscard]] bool valid() const noexcept {
        return min.x <= max.x && min.y <= max.y && min.z <= max.z;
    }

    // Transforms this local-space AABB by an affine 4x4 matrix into a tight world-space AABB.
    [[nodiscard]] AABB transformed(const glm::mat4& transform) const noexcept;
};

struct Frustum {
    // Inward-pointing normalized clip planes (nx, ny, nz, d) where dot(n, p) + d >= 0 is inside.
    // Order: Left, Right, Bottom, Top, Near, Far.
    std::array<glm::vec4, 6> planes{
        glm::vec4{ 0.0f, 0.0f, 0.0f, 1.0f },
        glm::vec4{ 0.0f, 0.0f, 0.0f, 1.0f },
        glm::vec4{ 0.0f, 0.0f, 0.0f, 1.0f },
        glm::vec4{ 0.0f, 0.0f, 0.0f, 1.0f },
        glm::vec4{ 0.0f, 0.0f, 0.0f, 1.0f },
        glm::vec4{ 0.0f, 0.0f, 0.0f, 1.0f },
    };

    // Extracts the 6 frustum planes from an OpenGL [-1, 1] NDC view-projection matrix (Gribb-Hartmann).
    [[nodiscard]] static Frustum from_view_projection(const glm::mat4& view_proj) noexcept;

    // Conservative AABB-frustum intersection test (returns false only when fully outside at least one plane).
    [[nodiscard]] bool intersects(const AABB& box) const noexcept;
};

} // namespace vulchovy::render
