#version 460 core

layout (location = 0) in vec3 a_position;
layout (location = 2) in vec2 a_uv;

layout (std140, binding = 0) uniform ShadowSceneBlock {
    mat4 u_light_view_proj;
};

layout (std140, binding = 1) uniform PerDrawBlock {
    mat4 u_model;
    vec4 u_alpha_params; // x = is_mask, y = alpha_cutoff, z = base_color_alpha
};

layout (location = 0) out vec2 v_uv;

void main() {
    v_uv        = a_uv;
    gl_Position = u_light_view_proj * u_model * vec4(a_position, 1.0);
}
