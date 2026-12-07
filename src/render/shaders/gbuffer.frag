#version 460 core

layout (location = 0) in vec3 v_world_pos;
layout (location = 1) in vec3 v_normal;

layout (location = 0) out vec4 g_position;
layout (location = 1) out vec4 g_normal;
layout (location = 2) out vec4 g_albedo_ao;
layout (location = 3) out vec4 g_material;
layout (location = 4) out vec4 g_emissive;

layout (std140, binding = 1) uniform PerDrawBlock {
    mat4 u_model;
    mat4 u_normal_matrix;
    vec4 u_albedo_ao;       // rgb = sRGB albedo, a = ao
    vec4 u_metallic_rough;  // x = metallic, y = roughness
    vec4 u_emissive;        // rgb = linear HDR emissive
};

void main() {
    g_position  = vec4(v_world_pos, 1.0);
    g_normal    = vec4(normalize(v_normal), 0.0);
    g_albedo_ao = clamp(u_albedo_ao, 0.0, 1.0);
    g_material  = vec4(clamp(u_metallic_rough.x, 0.0, 1.0), clamp(u_metallic_rough.y, 0.04, 1.0), 0.0, 0.0);
    g_emissive  = vec4(max(u_emissive.rgb, vec3(0.0)), 0.0);
}
