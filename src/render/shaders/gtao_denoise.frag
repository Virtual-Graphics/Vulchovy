#version 460 core

layout (location = 0) in vec2 v_uv;
layout (location = 0) out float o_ao;

layout (binding = 0) uniform sampler2D u_raw_ao;
layout (binding = 1) uniform sampler2D u_depth;
layout (binding = 2) uniform sampler2D u_normal;
layout (binding = 3) uniform sampler2D u_velocity;
layout (binding = 4) uniform sampler2D u_history_ao;

layout (std140, binding = 0) uniform GTAODenoiseUBO {
    mat4 u_inv_proj;
    vec4 u_params; // xy = 1.0 / width, 1.0 / height, z = temporal_valid, w = temporal_alpha
};

float linear_depth(vec2 uv, float d) {
    vec4 clip = vec4(uv * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
    vec4 view = u_inv_proj * clip;
    float w = abs(view.w) < 1e-6 ? (view.w < 0.0 ? -1e-6 : 1e-6) : view.w;
    return -view.z / w;
}

void main() {
    float center_d = textureLod(u_depth, v_uv, 0.0).r;
    if (center_d >= 0.99999) {
        o_ao = 1.0;
        return;
    }

    vec2 rcp = u_params.xy;
    float center_z = linear_depth(v_uv, center_d);
    vec3 center_n = normalize(textureLod(u_normal, v_uv, 0.0).xyz);
    float center_ao = textureLod(u_raw_ao, v_uv, 0.0).r;

    const float kGauss[3] = float[3](0.4026, 0.2442, 0.0545);
    float sum_ao = 0.0;
    float sum_w = 0.0;
    float min_ao = center_ao;
    float max_ao = center_ao;

    float depth_sigma = max(center_z * 0.05, 0.02);
    for (int y = -2; y <= 2; ++y) {
        for (int x = -2; x <= 2; ++x) {
            vec2 suv = clamp(v_uv + vec2(float(x), float(y)) * rcp, vec2(0.0), vec2(1.0));
            float sd = textureLod(u_depth, suv, 0.0).r;
            if (sd >= 0.99999) continue;

            float sao = textureLod(u_raw_ao, suv, 0.0).r;
            if (abs(x) <= 1 && abs(y) <= 1) {
                min_ao = min(min_ao, sao);
                max_ao = max(max_ao, sao);
            }

            float sz = linear_depth(suv, sd);
            vec3 sn = normalize(textureLod(u_normal, suv, 0.0).xyz);
            float w_spatial = kGauss[abs(x)] * kGauss[abs(y)];
            float w_depth = exp(-abs(sz - center_z) / depth_sigma);
            float w_normal = pow(max(dot(center_n, sn), 0.0), 8.0);
            float w = w_spatial * w_depth * w_normal;

            sum_ao += sao * w;
            sum_w += w;
        }
    }

    float spatial_ao = sum_w > 1e-5 ? (sum_ao / sum_w) : center_ao;

    if (u_params.z > 0.5) {
        vec2 vel = textureLod(u_velocity, v_uv, 0.0).xy;
        vec2 prev_uv = v_uv - vel;
        if (prev_uv.x >= 0.0 && prev_uv.x <= 1.0 && prev_uv.y >= 0.0 && prev_uv.y <= 1.0) {
            float hist_ao = textureLod(u_history_ao, prev_uv, 0.0).r;
            hist_ao = clamp(hist_ao, min_ao, max_ao);
            o_ao = mix(hist_ao, spatial_ao, u_params.w);
            return;
        }
    }

    o_ao = spatial_ao;
}
