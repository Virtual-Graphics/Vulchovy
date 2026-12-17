#include "render/debug_draw.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>

namespace vulchovy::render {
namespace {

std::vector<DebugLine>& line_buffer() {
    static std::vector<DebugLine> lines;
    return lines;
}

// Draws the 12 edges of a hexahedron whose corners are ordered:
// 0..3 = near/back face (CCW/CW), 4..7 = far/front face in matching order.
void draw_hexahedron(const glm::vec3 (&p)[8], const glm::vec4& color, bool depth_tested) {
    for (int i = 0; i < 4; ++i) {
        const int next = (i + 1) % 4;
        DebugDraw::draw_line(p[i], p[next], color, depth_tested);
        DebugDraw::draw_line(p[i + 4], p[next + 4], color, depth_tested);
        DebugDraw::draw_line(p[i], p[i + 4], color, depth_tested);
    }
}

void orthonormal_basis(const glm::vec3& normal, glm::vec3& out_u, glm::vec3& out_v) {
    const float len2 = glm::dot(normal, normal);
    const glm::vec3 n = len2 > 1e-12f ? normal / std::sqrt(len2) : glm::vec3{ 0.0f, 1.0f, 0.0f };
    const glm::vec3 ref = std::abs(n.y) < 0.99f ? glm::vec3{ 0.0f, 1.0f, 0.0f } : glm::vec3{ 1.0f, 0.0f, 0.0f };
    out_u = glm::normalize(glm::cross(ref, n));
    out_v = glm::cross(n, out_u);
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

void DebugDraw::draw_arrow(const glm::vec3& start, const glm::vec3& end,
                           const glm::vec4& color, bool depth_tested, float head_size) {
    draw_line(start, end, color, depth_tested);
    const glm::vec3 delta = end - start;
    const float len       = glm::length(delta);
    if (len <= 1e-5f || head_size <= 0.0f) return;

    const glm::vec3 dir = delta / len;
    const float head    = std::min(head_size, len * 0.45f);
    glm::vec3 u, v;
    orthonormal_basis(dir, u, v);
    const glm::vec3 base = end - dir * head;
    const float spread   = head * 0.45f;
    draw_line(end, base + u * spread, color, depth_tested);
    draw_line(end, base - u * spread, color, depth_tested);
    draw_line(end, base + v * spread, color, depth_tested);
    draw_line(end, base - v * spread, color, depth_tested);
}

void DebugDraw::draw_box(const glm::vec3& center, const glm::vec3& size,
                         const glm::vec4& color, bool depth_tested) {
    const glm::vec3 half = size * 0.5f;
    draw_aabb(center - half, center + half, color, depth_tested);
}

void DebugDraw::draw_aabb(const glm::vec3& min, const glm::vec3& max,
                          const glm::vec4& color, bool depth_tested) {
    const glm::vec3 p[8]{
        { min.x, min.y, min.z }, { max.x, min.y, min.z },
        { max.x, max.y, min.z }, { min.x, max.y, min.z },
        { min.x, min.y, max.z }, { max.x, min.y, max.z },
        { max.x, max.y, max.z }, { min.x, max.y, max.z },
    };
    draw_hexahedron(p, color, depth_tested);
}

void DebugDraw::draw_obb(const glm::vec3& center, const glm::quat& rotation, const glm::vec3& half_extents,
                         const glm::vec4& color, bool depth_tested) {
    const glm::vec3 p[8]{
        center + rotation * glm::vec3(-half_extents.x, -half_extents.y, -half_extents.z),
        center + rotation * glm::vec3( half_extents.x, -half_extents.y, -half_extents.z),
        center + rotation * glm::vec3( half_extents.x,  half_extents.y, -half_extents.z),
        center + rotation * glm::vec3(-half_extents.x,  half_extents.y, -half_extents.z),
        center + rotation * glm::vec3(-half_extents.x, -half_extents.y,  half_extents.z),
        center + rotation * glm::vec3( half_extents.x, -half_extents.y,  half_extents.z),
        center + rotation * glm::vec3( half_extents.x,  half_extents.y,  half_extents.z),
        center + rotation * glm::vec3(-half_extents.x,  half_extents.y,  half_extents.z),
    };
    draw_hexahedron(p, color, depth_tested);
}

void DebugDraw::draw_circle(const glm::vec3& center, const glm::vec3& normal, float radius,
                            const glm::vec4& color, bool depth_tested, int segments) {
    if (radius <= 0.0f || segments < 3) return;
    glm::vec3 u, v;
    orthonormal_basis(normal, u, v);
    const float two_pi = glm::two_pi<float>();
    for (int i = 0; i < segments; ++i) {
        const float a0 = two_pi * static_cast<float>(i) / static_cast<float>(segments);
        const float a1 = two_pi * static_cast<float>(i + 1) / static_cast<float>(segments);
        draw_line(center + (u * std::cos(a0) + v * std::sin(a0)) * radius,
                  center + (u * std::cos(a1) + v * std::sin(a1)) * radius,
                  color, depth_tested);
    }
}

void DebugDraw::draw_sphere(const glm::vec3& center, float radius,
                            const glm::vec4& color, bool depth_tested, int segments) {
    if (radius <= 0.0f || segments < 3) return;
    draw_circle(center, { 1.0f, 0.0f, 0.0f }, radius, color, depth_tested, segments);
    draw_circle(center, { 0.0f, 1.0f, 0.0f }, radius, color, depth_tested, segments);
    draw_circle(center, { 0.0f, 0.0f, 1.0f }, radius, color, depth_tested, segments);
}

void DebugDraw::draw_capsule(const glm::vec3& center, const glm::quat& rotation, float radius, float height,
                             const glm::vec4& color, bool depth_tested, int segments) {
    if (radius <= 0.0f || segments < 4) return;
    const float total_h  = std::max(height, radius * 2.0f);
    const float half_seg = std::max(0.0f, total_h * 0.5f - radius);
    auto to_world        = [&](const glm::vec3& local) { return center + rotation * local; };

    const glm::vec3 top{ 0.0f, half_seg, 0.0f };
    const glm::vec3 bot{ 0.0f, -half_seg, 0.0f };
    const glm::vec3 up_world = rotation * glm::vec3{ 0.0f, 1.0f, 0.0f };
    draw_circle(to_world(top), up_world, radius, color, depth_tested, segments);
    draw_circle(to_world(bot), up_world, radius, color, depth_tested, segments);

    const glm::vec3 rail_dirs[4]{
        { radius, 0.0f, 0.0f }, { -radius, 0.0f, 0.0f }, { 0.0f, 0.0f, radius }, { 0.0f, 0.0f, -radius }
    };
    for (const auto& d: rail_dirs) {
        draw_line(to_world(bot + d), to_world(top + d), color, depth_tested);
    }

    const int half_segs = std::max(2, segments / 2);
    const float pi      = glm::pi<float>();
    for (int i = 0; i < half_segs; ++i) {
        const float a0 = pi * static_cast<float>(i) / static_cast<float>(half_segs);
        const float a1 = pi * static_cast<float>(i + 1) / static_cast<float>(half_segs);
        draw_line(to_world(top + glm::vec3{ std::cos(a0) * radius, std::sin(a0) * radius, 0.0f }),
                  to_world(top + glm::vec3{ std::cos(a1) * radius, std::sin(a1) * radius, 0.0f }), color, depth_tested);
        draw_line(to_world(top + glm::vec3{ 0.0f, std::sin(a0) * radius, std::cos(a0) * radius }),
                  to_world(top + glm::vec3{ 0.0f, std::sin(a1) * radius, std::cos(a1) * radius }), color, depth_tested);
        draw_line(to_world(bot + glm::vec3{ std::cos(a0) * radius, -std::sin(a0) * radius, 0.0f }),
                  to_world(bot + glm::vec3{ std::cos(a1) * radius, -std::sin(a1) * radius, 0.0f }), color, depth_tested);
        draw_line(to_world(bot + glm::vec3{ 0.0f, -std::sin(a0) * radius, std::cos(a0) * radius }),
                  to_world(bot + glm::vec3{ 0.0f, -std::sin(a1) * radius, std::cos(a1) * radius }), color, depth_tested);
    }
}

void DebugDraw::draw_frustum(const glm::mat4& view_proj, const glm::vec4& color, bool depth_tested) {
    const glm::mat4 inv = glm::inverse(view_proj);
    static constexpr glm::vec3 kNdcCorners[8]{
        { -1.0f, -1.0f, -1.0f }, {  1.0f, -1.0f, -1.0f },
        {  1.0f,  1.0f, -1.0f }, { -1.0f,  1.0f, -1.0f },
        { -1.0f, -1.0f,  1.0f }, {  1.0f, -1.0f,  1.0f },
        {  1.0f,  1.0f,  1.0f }, { -1.0f,  1.0f,  1.0f },
    };
    glm::vec3 world[8];
    for (int i = 0; i < 8; ++i) {
        const glm::vec4 p = inv * glm::vec4(kNdcCorners[i], 1.0f);
        if (std::abs(p.w) <= 1e-6f) return;
        world[i] = glm::vec3(p) / p.w;
    }
    draw_hexahedron(world, color, depth_tested);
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
