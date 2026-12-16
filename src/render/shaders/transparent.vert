#version 460 core

layout (location = 0) in vec3 a_position;
layout (location = 1) in vec3 a_normal;
layout (location = 2) in vec2 a_uv;
layout (location = 3) in vec4 a_tangent;

const int kMaxPointLights = 64;
const int kShadowCascadeCount = 4;

struct PointLightData {
    vec4 position_range;
    vec4 color_intensity;
};

layout (std140, binding = 0) uniform ForwardSceneBlock {
    mat4 u_view_proj;
    vec4 u_view_pos;
    vec4 u_view_row2;
    vec4 u_ambient_color;
    vec4 u_dir_light_dir;
    vec4 u_dir_light_color;
    mat4 u_cascade_view_proj[kShadowCascadeCount];
    vec4 u_cascade_splits;
    vec4 u_cascade_texel_sizes;
    vec4 u_shadow_params;
    vec4 u_ibl_params;
    PointLightData u_point_lights[kMaxPointLights];
};

layout (std140, binding = 1) uniform PerDrawBlock {
    mat4 u_model;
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

void main() {
    vec4 world  = u_model * vec4(a_position, 1.0);
    v_world_pos = world.xyz;
    v_normal    = mat3(u_normal_matrix) * a_normal;
    v_uv        = a_uv;
    v_tangent   = vec4(mat3(u_model) * a_tangent.xyz, a_tangent.w);
    gl_Position = u_view_proj * world;
}
