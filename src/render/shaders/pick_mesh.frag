#version 460 core

layout (location = 0) out uint o_entity_id;

layout (std140, binding = 1) uniform PerDrawBlock {
    mat4  u_model;
    uvec4 u_entity_id;
};

void main() {
    o_entity_id = u_entity_id.x;
}
