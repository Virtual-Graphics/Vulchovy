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
layout (binding = 5) uniform sampler2DArrayShadow u_shadow_map;
layout (binding = 6) uniform samplerCube u_irradiance_map;
layout (binding = 7) uniform samplerCube u_prefilter_map;
layout (binding = 8) uniform sampler2D u_brdf_lut;

const int kMaxPointLights = 64;
const int kShadowCascadeCount = 4;
const float kPi = 3.14159265359;

const vec2 kPoissonDisk[16] = vec2[16](
    vec2(-0.94201624, -0.39906216), vec2( 0.94558609, -0.76890725),
    vec2(-0.09418410, -0.92938870), vec2( 0.34495938,  0.29387760),
    vec2(-0.91588581,  0.45771432), vec2(-0.81544232, -0.87912464),
    vec2(-0.38277543,  0.27676845), vec2( 0.97484398,  0.75648379),
    vec2( 0.44323325, -0.97511554), vec2( 0.53742981, -0.47373420),
    vec2(-0.26496911, -0.41893023), vec2( 0.79197514,  0.19090188),
    vec2(-0.24188840,  0.99706507), vec2(-0.81409955,  0.91437590),
    vec2( 0.19984126,  0.78641367), vec2( 0.14383161, -0.14100790)
);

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

float sample_cascade_pcf(int cascade, vec3 world_pos, vec3 N, vec3 L, mat2 rot) {
    float texel_world = u_cascade_texel_sizes[cascade];
    vec3 biased_pos = world_pos + N * (u_shadow_params.z * texel_world);
    vec4 light_clip = u_cascade_view_proj[cascade] * vec4(biased_pos, 1.0);
    vec3 proj = light_clip.xyz / light_clip.w;
    proj = proj * 0.5 + 0.5;

    if (proj.z > 1.0 || proj.z < 0.0 ||
            proj.x < 0.0 || proj.x > 1.0 || proj.y < 0.0 || proj.y > 1.0) {
        return 1.0;
    }

    float bias = max(u_shadow_params.y * (1.0 - dot(N, L)), u_shadow_params.y * 0.1);
    vec2 texel = 1.0 / vec2(textureSize(u_shadow_map, 0).xy);
    vec2 filter_radius = texel * 1.5;

    float sum = 0.0;
    for (int i = 0; i < 16; ++i) {
        vec2 offset = (rot * kPoissonDisk[i]) * filter_radius;
        sum += texture(u_shadow_map, vec4(proj.xy + offset, float(cascade), proj.z - bias));
    }
    return sum / 16.0;
}

float compute_shadow(vec3 world_pos, vec3 N, vec3 L) {
    if (u_shadow_params.x < 0.5) {
        return 1.0;
    }

    float view_depth = -dot(u_view_row2, vec4(world_pos, 1.0));
    if (view_depth > u_cascade_splits.w) {
        return 1.0;
    }

    int cascade = kShadowCascadeCount - 1;
    for (int i = 0; i < kShadowCascadeCount; ++i) {
        if (view_depth <= u_cascade_splits[i]) {
            cascade = i;
            break;
        }
    }

    float angle = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) * (2.0 * kPi);
    float s = sin(angle);
    float c = cos(angle);
    mat2 rot = mat2(c, -s, s, c);

    float shadow = sample_cascade_pcf(cascade, world_pos, N, L, rot);

    if (cascade < kShadowCascadeCount - 1) {
        float prev_split = cascade == 0 ? 0.0 : u_cascade_splits[cascade - 1];
        float curr_split = u_cascade_splits[cascade];
        float blend_start = mix(prev_split, curr_split, 0.90);
        if (view_depth > blend_start) {
            float blend_t = clamp((view_depth - blend_start) / max(curr_split - blend_start, 0.0001), 0.0, 1.0);
            float next_shadow = sample_cascade_pcf(cascade + 1, world_pos, N, L, rot);
            shadow = mix(shadow, next_shadow, blend_t);
        }
    }

    float fade_start = u_cascade_splits.w * 0.90;
    if (view_depth > fade_start) {
        float fade_t = clamp((view_depth - fade_start) / max(u_cascade_splits.w - fade_start, 0.0001), 0.0, 1.0);
        shadow = mix(shadow, 1.0, fade_t);
    }

    return shadow;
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
        vec3 irradiance = texture(u_irradiance_map, N).rgb;

        vec3 R = reflect(-V, N);
        vec3 prefiltered = textureLod(u_prefilter_map, R, roughness * u_ibl_params.z).rgb;
        vec2 brdf = texture(u_brdf_lut, vec2(NdotV, roughness)).rg;

        // Kulla-Conty multiple-scattering energy compensation (Fdez-Aguera 2019).
        vec3 FssEss = F * brdf.x + brdf.y;
        float Ems = max(1.0 - (brdf.x + brdf.y), 0.0);
        vec3 Favg = F0 + (1.0 - F0) / 21.0;
        vec3 FmsEms = FssEss * Favg * Ems / max(vec3(1.0) - Ems * Favg, vec3(0.0001));
        vec3 kD = max(vec3(1.0) - FssEss - FmsEms, vec3(0.0)) * (1.0 - metallic);

        vec3 specular_ibl = FssEss * prefiltered + FmsEms * irradiance;
        vec3 diffuse_ibl = kD * albedo * irradiance;
        ambient = (diffuse_ibl + specular_ibl) * ao * u_ibl_params.y;
    } else {
        ambient = u_ambient_color.rgb * albedo * ao * (1.0 - metallic * 0.5);
    }

    vec3 color = ambient + Lo + emissive;
    o_color = vec4(color, alpha);
}
