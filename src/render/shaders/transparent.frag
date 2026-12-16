#version 460 core

layout (location = 0) in vec3 v_world_pos;
layout (location = 1) in vec3 v_normal;
layout (location = 2) in vec2 v_uv;
layout (location = 3) in vec4 v_tangent;

layout (location = 0) out vec4 o_color;

layout (binding = 0) uniform sampler2D u_base_color_map;
layout (binding = 1) uniform sampler2D u_metallic_roughness_map;
layout (binding = 2) uniform sampler2D u_normal_map;
layout (binding = 3) uniform sampler2D u_occlusion_map;
layout (binding = 4) uniform sampler2D u_emissive_map;
layout (binding = 5) uniform sampler2DShadow u_shadow_map;
layout (binding = 6) uniform samplerCube u_irradiance_map;
layout (binding = 7) uniform samplerCube u_prefilter_map;
layout (binding = 8) uniform sampler2D u_brdf_lut;

const int kMaxPointLights = 64;
const float kPi = 3.14159265359;

struct PointLightData {
    vec4 position_range;
    vec4 color_intensity;
};

layout (std140, binding = 0) uniform ForwardSceneBlock {
    mat4 u_view_proj;
    vec4 u_view_pos;
    vec4 u_ambient_color;
    vec4 u_dir_light_dir;
    vec4 u_dir_light_color;
    mat4 u_light_view_proj;
    vec4 u_shadow_params;     // x = shadow_enabled, y = depth_bias, z = normal_bias, w = point_light_count
    vec4 u_ibl_params;        // x = has_ibl, y = ibl_intensity, z = max_prefilter_lod
    PointLightData u_point_lights[kMaxPointLights];
};

layout (std140, binding = 1) uniform PerDrawBlock {
    mat4 u_model;
    mat4 u_normal_matrix;
    vec4 u_base_color_factor; // linear RGBA
    vec4 u_pbr_factors;       // x = metallic, y = roughness, z = normal_scale, w = occlusion_strength
    vec4 u_emissive_alpha;    // rgb = linear HDR emissive, a = alpha_cutoff
    vec4 u_flags;             // x = unused, y = double_sided, z = has_normal_map, w = unused
};

float distribution_ggx(vec3 N, vec3 H, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float NdotH = max(dot(N, H), 0.0);
    float NdotH2 = NdotH * NdotH;
    float denom = NdotH2 * (a2 - 1.0) + 1.0;
    return a2 / max(kPi * denom * denom, 0.0001);
}

float geometry_schlick_ggx(float NdotV, float roughness) {
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    return NdotV / max(NdotV * (1.0 - k) + k, 0.0001);
}

float geometry_smith(vec3 N, vec3 V, vec3 L, float roughness) {
    float NdotV = max(dot(N, V), 0.0);
    float NdotL = max(dot(N, L), 0.0);
    return geometry_schlick_ggx(NdotV, roughness) * geometry_schlick_ggx(NdotL, roughness);
}

vec3 fresnel_schlick(float cos_theta, vec3 F0) {
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cos_theta, 0.0, 1.0), 5.0);
}

vec3 fresnel_schlick_roughness(float cos_theta, vec3 F0, float roughness) {
    return F0 + (max(vec3(1.0 - roughness), F0) - F0) * pow(clamp(1.0 - cos_theta, 0.0, 1.0), 5.0);
}

vec3 evaluate_pbr(vec3 N, vec3 V, vec3 L, vec3 albedo, float metallic, float roughness, vec3 F0) {
    float NdotL = max(dot(N, L), 0.0);
    if (NdotL <= 0.0) {
        return vec3(0.0);
    }
    vec3 H = normalize(V + L);
    float NdotV = max(dot(N, V), 0.0001);

    float D = distribution_ggx(N, H, roughness);
    float G = geometry_smith(N, V, L, roughness);
    vec3 F = fresnel_schlick(max(dot(H, V), 0.0), F0);

    vec3 specular = (D * G * F) / max(4.0 * NdotV * NdotL, 0.0001);
    vec3 kD = (vec3(1.0) - F) * (1.0 - metallic);
    return (kD * albedo / kPi + specular) * NdotL;
}

float compute_shadow(vec3 world_pos, vec3 N, vec3 L) {
    if (u_shadow_params.x < 0.5) {
        return 1.0;
    }

    vec4 light_clip = u_light_view_proj * vec4(world_pos + N * u_shadow_params.z, 1.0);
    vec3 proj = light_clip.xyz / light_clip.w;
    proj = proj * 0.5 + 0.5;

    if (proj.z > 1.0 || proj.z < 0.0 ||
            proj.x < 0.0 || proj.x > 1.0 || proj.y < 0.0 || proj.y > 1.0) {
        return 1.0;
    }

    const float bias = max(u_shadow_params.y * (1.0 - dot(N, L)), u_shadow_params.y * 0.1);
    const vec2 texel = 1.0 / vec2(textureSize(u_shadow_map, 0));

    float sum = 0.0;
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            sum += texture(u_shadow_map, vec3(proj.xy + vec2(x, y) * texel, proj.z - bias));
        }
    }
    return sum / 9.0;
}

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
            vec3 tangent_n = texture(u_normal_map, v_uv).xyz * 2.0 - 1.0;
            tangent_n.xy *= u_pbr_factors.z;
            N = normalize(mat3(T, B, N) * tangent_n);
        }
    }
    return N;
}

void main() {
    vec4 base_color = u_base_color_factor * texture(u_base_color_map, v_uv);
    vec3 albedo     = clamp(base_color.rgb, 0.0, 1.0);
    float alpha     = clamp(base_color.a, 0.0, 1.0);

    vec4 mr         = texture(u_metallic_roughness_map, v_uv);
    float metallic  = clamp(u_pbr_factors.x * mr.b, 0.0, 1.0);
    float roughness = clamp(u_pbr_factors.y * mr.g, 0.04, 1.0);
    float ao        = mix(1.0, texture(u_occlusion_map, v_uv).r, clamp(u_pbr_factors.w, 0.0, 1.0));
    vec3 emissive   = max(u_emissive_alpha.rgb * texture(u_emissive_map, v_uv).rgb, vec3(0.0));

    vec3 N  = compute_world_normal();
    vec3 V  = normalize(u_view_pos.xyz - v_world_pos);
    vec3 F0 = mix(vec3(0.04), albedo, metallic);

    vec3 Lo = vec3(0.0);

    if (u_dir_light_dir.w > 0.5) {
        vec3 L = normalize(-u_dir_light_dir.xyz);
        float shadow = compute_shadow(v_world_pos, N, L);
        Lo += evaluate_pbr(N, V, L, albedo, metallic, roughness, F0) * u_dir_light_color.rgb * shadow;
    }

    int point_count = min(int(u_shadow_params.w + 0.5), kMaxPointLights);
    for (int i = 0; i < point_count; ++i) {
        vec3 light_pos = u_point_lights[i].position_range.xyz;
        float range = max(u_point_lights[i].position_range.w, 0.001);
        vec3 to_light = light_pos - v_world_pos;
        float dist = length(to_light);
        if (dist < range) {
            vec3 L = to_light / max(dist, 0.0001);
            float ratio = dist / range;
            float ratio2 = ratio * ratio;
            float window = clamp(1.0 - ratio2 * ratio2, 0.0, 1.0);
            float attenuation = (window * window) / (dist * dist + 1.0);
            Lo += evaluate_pbr(N, V, L, albedo, metallic, roughness, F0) *
                  u_point_lights[i].color_intensity.rgb * attenuation;
        }
    }

    vec3 ambient;
    if (u_ibl_params.x > 0.5) {
        float NdotV = max(dot(N, V), 0.0);
        vec3 F = fresnel_schlick_roughness(NdotV, F0, roughness);
        vec3 kD = (vec3(1.0) - F) * (1.0 - metallic);
        vec3 irradiance = texture(u_irradiance_map, N).rgb;
        vec3 diffuse_ibl = irradiance * albedo;

        vec3 R = reflect(-V, N);
        vec3 prefiltered = textureLod(u_prefilter_map, R, roughness * u_ibl_params.z).rgb;
        vec2 brdf = texture(u_brdf_lut, vec2(NdotV, roughness)).rg;
        vec3 specular_ibl = prefiltered * (F * brdf.x + brdf.y);

        ambient = (kD * diffuse_ibl + specular_ibl) * ao * u_ibl_params.y;
    } else {
        ambient = u_ambient_color.rgb * albedo * ao * (1.0 - metallic * 0.5);
    }

    vec3 color = ambient + Lo + emissive;
    o_color = vec4(color, alpha);
}
