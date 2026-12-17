#version 460 core

layout (location = 0) in vec3 a_position;
layout (location = 1) in vec3 a_normal;
layout (location = 2) in vec2 a_uv;
layout (location = 3) in vec4 a_tangent;

layout (std140, binding = 0) uniform CameraBlock {
    mat4 u_view_proj;
    mat4 u_unjittered_view_proj;
    mat4 u_prev_view_proj;
    vec4 u_view_pos;
};

layout (std140, binding = 1) uniform PerDrawBlock {
    mat4 u_model;
    mat4 u_prev_model;
    mat4 u_normal_matrix;
    vec4 u_base_color_factor;
    vec4 u_pbr_factors;
    vec4 u_emissive_alpha;
    vec4 u_flags;
};

layout (location = 0) out vec3 v_world_pos;
layout (location = 1) out vec3 v_normal;
layout (location = 2) out vec2 v_uv;
layout (location = 3) out vec4 v_tangent;
layout (location = 4) out vec4 v_curr_clip;
layout (location = 5) out vec4 v_prev_clip;

void main() {
    vec4 world      = u_model * vec4(a_position, 1.0);
    vec4 prev_world = u_prev_model * vec4(a_position, 1.0);
    v_world_pos     = world.xyz;
    v_normal        = mat3(u_normal_matrix) * a_normal;
    v_uv            = a_uv;
    v_tangent       = vec4(mat3(u_model) * a_tangent.xyz, a_tangent.w);
    v_curr_clip     = u_unjittered_view_proj * world;
    v_prev_clip     = u_prev_view_proj * prev_world;
    gl_Position     = u_view_proj * world;
}
