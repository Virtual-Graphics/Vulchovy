#version 460 core

layout (location = 0) in vec3 v_ray_dir;
layout (location = 0) out vec4 o_color;

layout (binding = 0) uniform sampler2D u_skybox_map;

layout (std140, binding = 0) uniform SkyboxUBO {
    mat4 u_inv_view_proj;
    vec4 u_camera_pos;
    vec4 u_sun_direction; // xyz = toward sun, w = has_sun
    vec4 u_sun_color;     // rgb = sun color * intensity, w = has_skybox_map
    vec4 u_ambient_color; // rgb = ambient tint
};

const vec2 kInvAtan = vec2(0.15915494, 0.31830989); // 1 / (2*pi), 1 / pi

vec2 sample_spherical_uv(vec3 dir) {
    vec2 uv = vec2(atan(dir.z, dir.x), asin(clamp(dir.y, -1.0, 1.0)));
    return uv * kInvAtan + 0.5;
}

vec3 procedural_sky(vec3 dir) {
    float up = clamp(dir.y, -1.0, 1.0);
    vec3 zenith  = vec3(0.16, 0.34, 0.66) + u_ambient_color.rgb * 0.25;
    vec3 horizon = vec3(0.60, 0.73, 0.88) + u_ambient_color.rgb * 0.25;
    vec3 ground  = vec3(0.16, 0.17, 0.19) + u_ambient_color.rgb * 0.15;

    vec3 sky = up >= 0.0
        ? mix(horizon, zenith, pow(up, 0.55))
        : mix(horizon, ground, pow(-up, 0.45));

    if (u_sun_direction.w > 0.5) {
        vec3 sun_dir = normalize(u_sun_direction.xyz);
        float cos_theta = max(dot(dir, sun_dir), 0.0);
        float halo = pow(cos_theta, 32.0) * 0.35;
        float disc = smoothstep(0.9985, 0.9995, cos_theta);
        sky += u_sun_color.rgb * (halo + disc * 1.5);
    }
    return pow(max(sky, vec3(0.0)), vec3(2.2));
}

void main() {
    vec3 dir = normalize(v_ray_dir);
    vec3 color = (u_sun_color.w > 0.5)
        ? textureLod(u_skybox_map, sample_spherical_uv(dir), 0.0).rgb
        : procedural_sky(dir);
    o_color = vec4(color, 1.0);
}
