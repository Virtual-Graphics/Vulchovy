#version 460 core

layout (location = 0) in vec3 a_position;

layout (std140, binding = 0) uniform CameraBlock {
    mat4 u_view_proj;
    vec4 u_view_pos;
};

layout (std140, binding = 1) uniform PerDrawBlock {
    mat4  u_model;
    uvec4 u_entity_id;
};

void main() {
    gl_Position = u_view_proj * u_model * vec4(a_position, 1.0);
}
