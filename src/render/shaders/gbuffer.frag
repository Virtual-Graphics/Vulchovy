#version 460 core

layout (location = 0) in vec3 v_world_pos;
layout (location = 1) in vec3 v_normal;
layout (location = 2) in vec2 v_uv;
layout (location = 3) in vec4 v_tangent;
layout (location = 4) in vec4 v_curr_clip;
layout (location = 5) in vec4 v_prev_clip;

layout (location = 0) out vec4 g_position;
layout (location = 1) out vec4 g_normal;
layout (location = 2) out vec4 g_albedo_ao;
layout (location = 3) out vec4 g_material;
layout (location = 4) out vec4 g_emissive;
layout (location = 5) out vec2 g_velocity;

layout (binding = 0) uniform sampler2D u_base_color_map;
layout (binding = 1) uniform sampler2D u_metallic_roughness_map;
layout (binding = 2) uniform sampler2D u_normal_map;
layout (binding = 3) uniform sampler2D u_occlusion_map;
layout (binding = 4) uniform sampler2D u_emissive_map;

layout (std140, binding = 1) uniform PerDrawBlock {
    mat4 u_model;
    mat4 u_prev_model;
    mat4 u_normal_matrix;
    vec4 u_base_color_factor; // linear RGBA
    vec4 u_pbr_factors;       // x = metallic, y = roughness, z = normal_scale, w = occlusion_strength
    vec4 u_emissive_alpha;    // rgb = linear HDR emissive, a = alpha_cutoff
    vec4 u_flags;             // x = is_alpha_mask, y = double_sided, z = has_normal_map, w = unused
};

vec3 compute_world_normal() {
    vec3 N = normalize(v_normal);
    if (u_flags.y > 0.5 && !gl_FrontFacing) {
        N = -N;
    }
    if (u_flags.z > 0.5) {
        float t_len2 = dot(v_tangent.xyz, v_tangent.xyz);
        if (t_len2 > 1e-6) {
            vec3 T = normalize(v_tangent.xyz - N * dot(v_tangent.xyz, N));
            float sign_w = v_tangent.w < 0.0 ? -1.0 : 1.0;
            vec3 B = cross(N, T) * sign_w;
            vec3 raw_n = texture(u_normal_map, v_uv).xyz;
            vec3 tangent_n;
            tangent_n.xy = (raw_n.xy * 2.0 - 1.0) * u_pbr_factors.z;
            tangent_n.z  = (raw_n.z < 0.01)
                ? sqrt(max(1.0 - dot(tangent_n.xy, tangent_n.xy), 0.0))
                : (raw_n.z * 2.0 - 1.0);
            N = normalize(mat3(T, B, N) * tangent_n);
        }
    }
    return N;
}

void main() {
    vec4 base_color = u_base_color_factor * texture(u_base_color_map, v_uv);
    if (u_flags.x > 0.5 && base_color.a < u_emissive_alpha.a) {
        discard;
    }

    vec3 world_n = compute_world_normal();

    vec4 mr = texture(u_metallic_roughness_map, v_uv);
    float metallic  = clamp(u_pbr_factors.x * mr.b, 0.0, 1.0);
    float roughness = clamp(u_pbr_factors.y * mr.g, 0.04, 1.0);

    // Geometric specular anti-aliasing (Kaplanyan & Hill 2016 / Filament):
    // widen roughness where screen-space normal variance is high (distant thin geometry & bump maps).
    vec3 dndu = dFdx(world_n);
    vec3 dndv = dFdy(world_n);
    float normal_variance = clamp(0.25 * (dot(dndu, dndu) + dot(dndv, dndv)), 0.0, 0.18);
    roughness = sqrt(clamp(roughness * roughness + normal_variance, 0.0016, 1.0));

    float ao        = mix(1.0, texture(u_occlusion_map, v_uv).r, clamp(u_pbr_factors.w, 0.0, 1.0));
    vec3 emissive   = max(u_emissive_alpha.rgb * texture(u_emissive_map, v_uv).rgb, vec3(0.0));

    g_position  = vec4(v_world_pos, 1.0);
    g_normal    = vec4(world_n, 0.0);
    g_albedo_ao = vec4(clamp(base_color.rgb, 0.0, 1.0), clamp(ao, 0.0, 1.0));
    g_material  = vec4(metallic, roughness, 0.0, 0.0);
    g_emissive  = vec4(emissive, 0.0);

    vec2 curr_ndc = v_curr_clip.xy / max(v_curr_clip.w, 1e-6);
    vec2 prev_ndc = v_prev_clip.xy / max(v_prev_clip.w, 1e-6);
    g_velocity    = (curr_ndc - prev_ndc) * 0.5;
}
