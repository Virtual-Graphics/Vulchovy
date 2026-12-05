#version 460 core

layout (location = 0) in vec3 a_position;
layout (location = 1) in vec3 a_normal;

layout (std140, binding = 0) uniform CameraBlock {
    mat4 u_view_proj;
    vec4 u_view_pos;
};

// Per-draw data: transform and material.  Bound once per draw call.
layout (std140, binding = 2) uniform PerDrawBlock {
    mat4 u_model;
    mat4 u_normal_matrix;    // mat3 stored in a mat4; use mat3(u_normal_matrix)
    vec4 u_diffuse;
    vec4 u_specular_shininess; // xyz = specular, w = shininess
};

out vec3 v_world_pos;
out vec3 v_normal;

void main() {
    vec4 world = u_model * vec4(a_position, 1.0);
    v_world_pos = world.xyz;
    v_normal = mat3(u_normal_matrix) * a_normal;
    gl_Position = u_view_proj * world;
}
