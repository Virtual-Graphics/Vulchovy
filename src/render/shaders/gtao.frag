#version 460 core

layout (location = 0) in vec2 v_uv;
layout (location = 0) out float o_ao;

layout (binding = 0) uniform sampler2D u_depth;
layout (binding = 1) uniform sampler2D u_normal;

layout (std140, binding = 0) uniform GTAOUBO {
    mat4 u_inv_proj;
    mat4 u_view;
    vec4 u_params; // x = width, y = height, z = radius, w = intensity
    vec4 u_extra;  // x = proj_11, y = frame_index, z = slice_count, w = steps_per_slice
};

const float kPi           = 3.14159265359;
const float kHalfPi       = 1.57079632679;
const float kFalloffStart = 0.2;

float interleaved_gradient_noise(vec2 pixel) {
    return fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715))));
}

vec3 view_pos_from_depth(vec2 uv, float depth) {
    vec4 clip = vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec4 view = u_inv_proj * clip;
    float w = abs(view.w) < 1e-6 ? (view.w < 0.0 ? -1e-6 : 1e-6) : view.w;
    return view.xyz / w;
}

float integrate_arc(float h1, float h2, float n, float cos_n) {
    float sin_n = sin(n);
    float a = -cos(2.0 * h1 - n) + cos_n + 2.0 * h1 * sin_n;
    float b = -cos(2.0 * h2 - n) + cos_n + 2.0 * h2 * sin_n;
    return 0.25 * (a + b);
}

void main() {
    float depth = textureLod(u_depth, v_uv, 0.0).r;
    if (depth >= 0.99999) {
        o_ao = 1.0;
        return;
    }

    vec3 world_n = textureLod(u_normal, v_uv, 0.0).xyz;
    float n_len = length(world_n);
    if (n_len < 1e-4) {
        o_ao = 1.0;
        return;
    }

    vec3 P = view_pos_from_depth(v_uv, depth);
    vec3 N = normalize(mat3(u_view) * (world_n / n_len));
    vec3 V = normalize(-P);

    vec2 res = u_params.xy;
    vec2 rcp_res = 1.0 / max(res, vec2(1.0));
    float radius = max(u_params.z, 0.01);
    float intensity = max(u_params.w, 0.0);

    float view_depth = max(-P.z, 0.01);
    float screen_radius = (radius * 0.5 * abs(u_extra.x) * res.y) / view_depth;
    if (screen_radius < 2.0) {
        o_ao = 1.0;
        return;
    }
    screen_radius = min(screen_radius, 96.0);

    vec2 pixel = gl_FragCoord.xy;
    float temporal_rot = mod(u_extra.y, 6.0) * 1.04719755; // pi / 3 per frame
    float noise_slice = interleaved_gradient_noise(pixel + vec2(mod(u_extra.y, 64.0) * 5.588238));
    float noise_step  = interleaved_gradient_noise(pixel.yx + vec2(mod(u_extra.y, 64.0) * 7.123456));

    int slice_count = max(int(u_extra.z + 0.5), 1);
    int steps_per_slice = max(int(u_extra.w + 0.5), 1);
    float falloff_range = max(radius * (1.0 - kFalloffStart), 1e-4);

    float visibility = 0.0;
    for (int s = 0; s < slice_count; ++s) {
        float phi = (float(s) + noise_slice) * (kPi / float(slice_count)) + temporal_rot;
        vec2 omega = vec2(cos(phi), sin(phi));

        vec3 dir_v = vec3(omega.x, omega.y, 0.0);
        vec3 ortho_dir = dir_v - dot(dir_v, V) * V;
        vec3 axis_v = normalize(cross(ortho_dir, V));
        vec3 proj_n = N - axis_v * dot(N, axis_v);
        float proj_n_len = length(proj_n);
        if (proj_n_len < 1e-5) {
            visibility += 1.0;
            continue;
        }

        float cos_n = clamp(dot(proj_n, V) / proj_n_len, -1.0, 1.0);
        float sign_n = dot(ortho_dir, proj_n) >= 0.0 ? 1.0 : -1.0;
        float n = sign_n * acos(cos_n);

        float max_c1 = -1.0;
        float max_c2 = -1.0;

        for (int step = 0; step < steps_per_slice; ++step) {
            float t = (float(step) + 0.25 + 0.75 * noise_step) / float(steps_per_slice);
            t *= t;
            vec2 sample_offset = omega * max(t * screen_radius, 1.0) * rcp_res;

            vec2 uv1 = v_uv - sample_offset;
            if (uv1.x >= 0.0 && uv1.x <= 1.0 && uv1.y >= 0.0 && uv1.y <= 1.0) {
                float d1 = textureLod(u_depth, uv1, 0.0).r;
                if (d1 < 0.99999) {
                    vec3 s1 = view_pos_from_depth(uv1, d1) - P;
                    float len1 = length(s1);
                    if (len1 > 1e-4 && len1 < radius) {
                        float falloff = clamp((radius - len1) / falloff_range, 0.0, 1.0);
                        float c1 = mix(-1.0, dot(s1, V) / len1, falloff);
                        max_c1 = max(max_c1, c1);
                    }
                }
            }

            vec2 uv2 = v_uv + sample_offset;
            if (uv2.x >= 0.0 && uv2.x <= 1.0 && uv2.y >= 0.0 && uv2.y <= 1.0) {
                float d2 = textureLod(u_depth, uv2, 0.0).r;
                if (d2 < 0.99999) {
                    vec3 s2 = view_pos_from_depth(uv2, d2) - P;
                    float len2 = length(s2);
                    if (len2 > 1e-4 && len2 < radius) {
                        float falloff = clamp((radius - len2) / falloff_range, 0.0, 1.0);
                        float c2 = mix(-1.0, dot(s2, V) / len2, falloff);
                        max_c2 = max(max_c2, c2);
                    }
                }
            }
        }

        float h1 = -acos(clamp(max_c1, -1.0, 1.0));
        float h2 =  acos(clamp(max_c2, -1.0, 1.0));
        h1 = n + max(h1 - n, -kHalfPi);
        h2 = n + min(h2 - n,  kHalfPi);

        visibility += proj_n_len * integrate_arc(h1, h2, n, cos_n);
    }

    visibility = clamp(visibility / float(slice_count), 0.0, 1.0);
    o_ao = pow(visibility, intensity);
}
