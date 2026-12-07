#include "render/debug_draw.h"

namespace vulchovy::render {
namespace {

std::vector<DebugLine>& line_buffer() {
    static std::vector<DebugLine> lines;
    return lines;
}

} // namespace

void DebugDraw::draw_line(const glm::vec3& start, const glm::vec3& end,
                          const glm::vec4& color, bool depth_tested) {
    line_buffer().push_back(DebugLine{
        .start        = start,
        .end          = end,
        .color        = color,
        .depth_tested = depth_tested,
    });
}

void DebugDraw::draw_ray(const glm::vec3& origin, const glm::vec3& direction,
                         const glm::vec4& color, bool depth_tested) {
    draw_line(origin, origin + direction, color, depth_tested);
}

void DebugDraw::draw_box(const glm::vec3& center, const glm::vec3& size,
                         const glm::vec4& color, bool depth_tested) {
    const glm::vec3 half = size * 0.5f;
    const glm::vec3 p[8]{
        center + glm::vec3(-half.x, -half.y, -half.z),
        center + glm::vec3( half.x, -half.y, -half.z),
        center + glm::vec3( half.x,  half.y, -half.z),
        center + glm::vec3(-half.x,  half.y, -half.z),
        center + glm::vec3(-half.x, -half.y,  half.z),
        center + glm::vec3( half.x, -half.y,  half.z),
        center + glm::vec3( half.x,  half.y,  half.z),
        center + glm::vec3(-half.x,  half.y,  half.z),
    };
    for (int i = 0; i < 4; ++i) {
        const int next = (i + 1) % 4;
        draw_line(p[i], p[next], color, depth_tested);
        draw_line(p[i + 4], p[next + 4], color, depth_tested);
        draw_line(p[i], p[i + 4], color, depth_tested);
    }
}

void DebugDraw::draw_axes(const glm::vec3& origin, float size, bool depth_tested) {
    draw_line(origin, origin + glm::vec3(size, 0.0f, 0.0f), { 0.95f, 0.25f, 0.25f, 1.0f }, depth_tested);
    draw_line(origin, origin + glm::vec3(0.0f, size, 0.0f), { 0.25f, 0.90f, 0.35f, 1.0f }, depth_tested);
    draw_line(origin, origin + glm::vec3(0.0f, 0.0f, size), { 0.28f, 0.52f, 0.95f, 1.0f }, depth_tested);
}

std::vector<DebugLine> DebugDraw::take_lines() {
    auto& lines = line_buffer();
    std::vector<DebugLine> out;
    out.swap(lines);
    return out;
}

void DebugDraw::clear() {
    line_buffer().clear();
}

} // namespace vulchovy::render
