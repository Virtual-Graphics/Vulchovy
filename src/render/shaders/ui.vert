#version 460 core

layout (location = 0) in vec2 a_position;
layout (location = 1) in vec4 a_color;
layout (location = 2) in vec3 a_uv_tex;
layout (location = 3) in vec2 a_mode_px;

layout (std140, binding = 0) uniform UIBlock {
    mat4 u_proj;
};

layout (location = 0) out vec4 v_color;
layout (location = 1) out vec2 v_uv;
layout (location = 2) flat out float v_tex_index;
layout (location = 3) flat out float v_mode;
layout (location = 4) flat out float v_px_range;

void main() {
    v_color     = a_color;
    v_uv        = a_uv_tex.xy;
    v_tex_index = a_uv_tex.z;
    v_mode      = a_mode_px.x;
    v_px_range  = a_mode_px.y;
    gl_Position = u_proj * vec4(a_position, 0.0, 1.0);
}
