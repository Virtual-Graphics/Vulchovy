#version 460 core

layout (location = 0) in vec3 a_position;
layout (location = 1) in vec4 a_color;
layout (location = 2) in vec3 a_uv_tex;

layout (std140, binding = 0) uniform CameraBlock {
    mat4 u_view_proj;
    vec4 u_view_pos;
};

layout (location = 0) out vec4 v_color;
layout (location = 1) out vec2 v_uv;
layout (location = 2) flat out float v_tex_index;

void main() {
    v_color     = a_color;
    v_uv        = a_uv_tex.xy;
    v_tex_index = a_uv_tex.z;
    gl_Position = u_view_proj * vec4(a_position, 1.0);
}
