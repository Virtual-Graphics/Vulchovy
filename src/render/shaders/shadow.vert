#version 460 core

layout (location = 0) in vec3 a_position;

layout (std140, binding = 0) uniform ShadowSceneBlock {
    mat4 u_light_view_proj;
};

layout (std140, binding = 1) uniform PerDrawBlock {
    mat4 u_model;
};

void main() {
    gl_Position = u_light_view_proj * u_model * vec4(a_position, 1.0);
}
