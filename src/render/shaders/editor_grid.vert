#version 460 core

layout (std140, binding = 0) uniform GridBlock {
    mat4 u_view_proj;
    vec4 u_view_pos; // xyz = camera world position
    vec4 u_params;   // x = minor_step, y = major_step, z = grid_radius, w = fade_start
};

layout (location = 0) out vec3 v_world_pos;

const vec2 kQuadVerts[6] = vec2[6](
    vec2(-1.0, -1.0),
    vec2( 1.0, -1.0),
    vec2( 1.0,  1.0),
    vec2(-1.0, -1.0),
    vec2( 1.0,  1.0),
    vec2(-1.0,  1.0)
);

void main() {
    float major_step  = max(u_params.y, 1.0);
    float grid_radius = max(u_params.z, 10.0);
    vec2 snapped_xz   = floor(u_view_pos.xz / major_step) * major_step;
    vec2 world_xz     = snapped_xz + kQuadVerts[gl_VertexID] * grid_radius;

    v_world_pos = vec3(world_xz.x, 0.0, world_xz.y);
    gl_Position = u_view_proj * vec4(v_world_pos, 1.0);
}
