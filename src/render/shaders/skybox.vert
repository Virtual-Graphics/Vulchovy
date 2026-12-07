#version 460 core

layout (std140, binding = 0) uniform SkyboxUBO {
    mat4 u_inv_view_proj;
    vec4 u_camera_pos;
    vec4 u_sun_direction; // xyz = toward sun, w = has_sun
    vec4 u_sun_color;     // rgb = sun color * intensity, w = has_skybox_map
    vec4 u_ambient_color; // rgb = ambient tint
};

layout (location = 0) out vec3 v_ray_dir;

void main() {
    vec2 pos = vec2((gl_VertexID == 1) ? 3.0 : -1.0, (gl_VertexID == 2) ? 3.0 : -1.0);
    vec4 world = u_inv_view_proj * vec4(pos, 1.0, 1.0);
    v_ray_dir = (world.xyz / world.w) - u_camera_pos.xyz;
    gl_Position = vec4(pos, 1.0, 1.0);
}
