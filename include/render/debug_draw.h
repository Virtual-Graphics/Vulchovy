#pragma once

#include "render/render_data.h"

#include <glm/glm.hpp>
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
    static void draw_box(const glm::vec3& center, const glm::vec3& size,
                         const glm::vec4& color = { 1.0f, 1.0f, 1.0f, 1.0f },
                         bool depth_tested = true);
    static void draw_axes(const glm::vec3& origin, float size = 1.0f, bool depth_tested = true);

    static std::vector<DebugLine> take_lines();
    static void clear();
};

} // namespace vulchovy::render
