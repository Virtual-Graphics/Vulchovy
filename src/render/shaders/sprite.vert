#version 460 core

layout (location = 0) in vec2 a_position;
layout (location = 1) in vec2 a_uv;

layout (std140, binding = 0) uniform CameraBlock {
    mat4 u_view_proj;
    vec4 u_view_pos;
};

// Per-draw data shared with the fragment stage.  Bound once per draw call.
layout (std140, binding = 1) uniform PerDrawBlock {
    mat4 u_model;
    vec4 u_color;
    vec4 u_uv_rect;
    vec2 u_flip;
    vec2 _pad;
};

out vec2 v_uv;

void main() {
    v_uv = a_uv;
    gl_Position = u_view_proj * u_model * vec4(a_position, 0.0, 1.0);
}
