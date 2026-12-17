#version 460 core

layout (location = 0) in vec2 v_uv;
layout (location = 0) out vec4 o_color;

layout (binding = 0) uniform sampler2D u_current_color;
layout (binding = 1) uniform sampler2D u_history_color;
layout (binding = 2) uniform sampler2D u_velocity;
layout (binding = 3) uniform sampler2D u_depth;

layout (std140, binding = 0) uniform TAAUBO {
    mat4 u_inv_view_proj;
    mat4 u_prev_view_proj;
    vec4 u_params; // xy = 1.0 / width, 1.0 / height, z = history_valid, w = base_blend_factor
};

float luminance(vec3 c) {
    return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

vec3 tonemap_karis(vec3 c) {
    return c / (1.0 + max(luminance(c), 0.0));
}

vec3 inv_tonemap_karis(vec3 c) {
    return c / max(1.0 - max(luminance(c), 0.0), 0.0001);
}

vec3 rgb_to_ycocg(vec3 rgb) {
    return vec3(
         0.25 * rgb.r + 0.50 * rgb.g + 0.25 * rgb.b,
         0.50 * rgb.r                - 0.50 * rgb.b,
        -0.25 * rgb.r + 0.50 * rgb.g - 0.25 * rgb.b
    );
}

vec3 ycocg_to_rgb(vec3 ycocg) {
    float tmp = ycocg.x - ycocg.z;
    return vec3(tmp + ycocg.y, ycocg.x + ycocg.z, tmp - ycocg.y);
}

vec3 clip_aabb(vec3 box_min, vec3 box_max, vec3 history) {
    vec3 p_clip = 0.5 * (box_max + box_min);
    vec3 e_clip = 0.5 * (box_max - box_min) + 1e-6;
    vec3 v_clip = history - p_clip;
    vec3 v_unit = v_clip / e_clip;
    vec3 a_unit = abs(v_unit);
    float ma_unit = max(a_unit.x, max(a_unit.y, a_unit.z));
    if (ma_unit > 1.0) {
        return p_clip + v_clip / ma_unit;
    }
    return history;
}

// Evaluate Catmull-Rom 5-tap in Karis-tonemapped space so negative sidelobes never ring HDR fireflies.
vec3 sample_history_catmull_rom_tm(vec2 uv, vec2 rcp_size) {
    vec2 tex_size = 1.0 / rcp_size;
    vec2 sample_pos = uv * tex_size;
    vec2 tex_pos1 = floor(sample_pos - 0.5) + 0.5;
    vec2 f = sample_pos - tex_pos1;

    vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    vec2 w3 = f * f * (-0.5 + 0.5 * f);

    vec2 w12 = w1 + w2;
    vec2 offset12 = w2 / max(w12, vec2(1e-5));

    vec2 tex_pos0  = (tex_pos1 - 1.0) * rcp_size;
    vec2 tex_pos3  = (tex_pos1 + 2.0) * rcp_size;
    vec2 tex_pos12 = (tex_pos1 + offset12) * rcp_size;

    vec3 s0 = tonemap_karis(max(textureLod(u_history_color, vec2(tex_pos12.x, tex_pos0.y),  0.0).rgb, vec3(0.0)));
    vec3 s1 = tonemap_karis(max(textureLod(u_history_color, vec2(tex_pos0.x,  tex_pos12.y), 0.0).rgb, vec3(0.0)));
    vec3 s2 = tonemap_karis(max(textureLod(u_history_color, vec2(tex_pos12.x, tex_pos12.y), 0.0).rgb, vec3(0.0)));
    vec3 s3 = tonemap_karis(max(textureLod(u_history_color, vec2(tex_pos3.x,  tex_pos12.y), 0.0).rgb, vec3(0.0)));
    vec3 s4 = tonemap_karis(max(textureLod(u_history_color, vec2(tex_pos12.x, tex_pos3.y),  0.0).rgb, vec3(0.0)));

    float wt0 = w12.x * w0.y;
    float wt1 = w0.x  * w12.y;
    float wt2 = w12.x * w12.y;
    float wt3 = w3.x  * w12.y;
    float wt4 = w12.x * w3.y;
    float weight_sum = wt0 + wt1 + wt2 + wt3 + wt4;

    vec3 result = (s0 * wt0 + s1 * wt1 + s2 * wt2 + s3 * wt3 + s4 * wt4) / max(weight_sum, 1e-5);
    vec3 min_s = min(s2, min(min(s0, s1), min(s3, s4)));
    vec3 max_s = max(s2, max(max(s0, s1), max(s3, s4)));
    return clamp(result, min_s, max_s);
}

void main() {
    vec4 current_sample = textureLod(u_current_color, v_uv, 0.0);
    vec3 current_rgb = max(current_sample.rgb, vec3(0.0));
    if (u_params.z < 0.5) {
        o_color = vec4(current_rgb, current_sample.a);
        return;
    }

    vec2 rcp = u_params.xy;

    // Closest-depth 3x3 velocity dilation to avoid foreground edge ghosting.
    float best_depth = 1.0;
    vec2 best_offset = vec2(0.0);
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            vec2 off = vec2(float(x), float(y));
            float d = textureLod(u_depth, v_uv + off * rcp, 0.0).r;
            if (d < best_depth) {
                best_depth = d;
                best_offset = off;
            }
        }
    }

    vec2 velocity;
    if (best_depth < 0.99999) {
        velocity = textureLod(u_velocity, v_uv + best_offset * rcp, 0.0).xy;
    } else {
        vec4 ndc = vec4(v_uv * 2.0 - 1.0, 1.0, 1.0);
        vec4 world = u_inv_view_proj * ndc;
        world /= max(abs(world.w), 1e-6) * (world.w < 0.0 ? -1.0 : 1.0);
        vec4 prev_clip = u_prev_view_proj * world;
        vec2 prev_uv_bg = (prev_clip.xy / max(abs(prev_clip.w), 1e-6) * (prev_clip.w < 0.0 ? -1.0 : 1.0)) * 0.5 + 0.5;
        velocity = v_uv - prev_uv_bg;
    }

    vec2 prev_uv = v_uv - velocity;
    if (prev_uv.x < 0.0 || prev_uv.x > 1.0 || prev_uv.y < 0.0 || prev_uv.y > 1.0) {
        o_color = vec4(current_rgb, current_sample.a);
        return;
    }

    // Blended 3x3 box + 5-tap cross moments in Karis-tonemapped YCoCg space.
    vec3 m1_9 = vec3(0.0);
    vec3 m2_9 = vec3(0.0);
    vec3 m1_5 = vec3(0.0);
    vec3 m2_5 = vec3(0.0);
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            vec3 c = max(textureLod(u_current_color, v_uv + vec2(float(x), float(y)) * rcp, 0.0).rgb, vec3(0.0));
            vec3 ycocg = rgb_to_ycocg(tonemap_karis(c));
            m1_9 += ycocg;
            m2_9 += ycocg * ycocg;
            if (abs(x) + abs(y) <= 1) {
                m1_5 += ycocg;
                m2_5 += ycocg * ycocg;
            }
        }
    }
    vec3 mu_9    = m1_9 / 9.0;
    vec3 sigma_9 = sqrt(max(m2_9 / 9.0 - mu_9 * mu_9, vec3(0.0)));
    vec3 mu_5    = m1_5 / 5.0;
    vec3 sigma_5 = sqrt(max(m2_5 / 5.0 - mu_5 * mu_5, vec3(0.0)));
    vec3 mu      = 0.5 * (mu_9 + mu_5);
    vec3 sigma   = 0.5 * (sigma_9 + sigma_5);

    // Motion-adaptive variance box & blend factor: wide & calm when static, tight & responsive when moving.
    float speed_px = length(velocity / max(rcp, vec2(1e-6)));
    float motion_t = clamp(speed_px * 0.25, 0.0, 1.0);
    float gamma    = mix(1.5, 0.9, motion_t);
    vec3 box_min   = mu - gamma * sigma;
    vec3 box_max   = mu + gamma * sigma;

    vec3 history_tm    = sample_history_catmull_rom_tm(prev_uv, rcp);
    vec3 history_ycocg = clip_aabb(box_min, box_max, rgb_to_ycocg(history_tm));
    history_tm         = clamp(ycocg_to_rgb(history_ycocg), vec3(0.0), vec3(1.0));

    vec3 current_tm = tonemap_karis(current_rgb);

    // Luminance-difference anti-flicker + Karis inverse-luminance blend weighting.
    float luma_curr = luminance(current_tm);
    float luma_hist = luminance(history_tm);
    float unbiased_diff = abs(luma_curr - luma_hist) / max(luma_curr, max(luma_hist, 0.2));
    float anti_flicker  = 1.0 - 0.5 * clamp(unbiased_diff * unbiased_diff, 0.0, 1.0);

    float base_alpha = mix(u_params.w, 0.16, motion_t);
    float alpha      = base_alpha * mix(anti_flicker, 1.0, motion_t);

    float w_curr = alpha / (1.0 + luma_curr);
    float w_hist = (1.0 - alpha) / (1.0 + luma_hist);
    vec3 resolved_tm  = (history_tm * w_hist + current_tm * w_curr) / max(w_hist + w_curr, 1e-5);
    vec3 resolved_rgb = max(inv_tonemap_karis(resolved_tm), vec3(0.0));

    o_color = vec4(resolved_rgb, current_sample.a);
}
