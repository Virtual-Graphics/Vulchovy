#pragma once

#include "render/render_data.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <vector>

namespace vulchovy::render {

class DebugDraw {
public:
    static void draw_line(const glm::vec3& start, const glm::vec3& end,
                          const glm::vec4& color = { 1.0f, 1.0f, 1.0f, 1.0f },
                          bool depth_tested = true);
    static void draw_ray(const glm::vec3& origin, const glm::vec3& direction,
                         const glm::vec4& color = { 1.0f, 1.0f, 1.0f, 1.0f },
                         bool depth_tested = true);
    static void draw_arrow(const glm::vec3& start, const glm::vec3& end,
                           const glm::vec4& color = { 1.0f, 1.0f, 1.0f, 1.0f },
                           bool depth_tested = true, float head_size = 0.2f);
    static void draw_box(const glm::vec3& center, const glm::vec3& size,
                         const glm::vec4& color = { 1.0f, 1.0f, 1.0f, 1.0f },
                         bool depth_tested = true);
    static void draw_aabb(const glm::vec3& min, const glm::vec3& max,
                          const glm::vec4& color = { 1.0f, 1.0f, 1.0f, 1.0f },
                          bool depth_tested = true);
    static void draw_obb(const glm::vec3& center, const glm::quat& rotation, const glm::vec3& half_extents,
                         const glm::vec4& color = { 1.0f, 1.0f, 1.0f, 1.0f },
                         bool depth_tested = true);
    static void draw_circle(const glm::vec3& center, const glm::vec3& normal, float radius,
                            const glm::vec4& color = { 1.0f, 1.0f, 1.0f, 1.0f },
                            bool depth_tested = true, int segments = 24);
    static void draw_sphere(const glm::vec3& center, float radius,
                            const glm::vec4& color = { 1.0f, 1.0f, 1.0f, 1.0f },
                            bool depth_tested = true, int segments = 24);
    static void draw_capsule(const glm::vec3& center, const glm::quat& rotation, float radius, float height,
                             const glm::vec4& color = { 1.0f, 1.0f, 1.0f, 1.0f },
                             bool depth_tested = true, int segments = 24);
    static void draw_frustum(const glm::mat4& view_proj,
                             const glm::vec4& color = { 1.0f, 1.0f, 1.0f, 1.0f },
                             bool depth_tested = true);
    static void draw_axes(const glm::vec3& origin, float size = 1.0f, bool depth_tested = true);

    static std::vector<DebugLine> take_lines();
    static void clear();
};

} // namespace vulchovy::render
