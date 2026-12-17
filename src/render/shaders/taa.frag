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
    vec4 u_params; // xy = 1.0 / width, 1.0 / height, z = history_valid, w = blend_factor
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

vec3 clip_aabb(vec3 box_min, vec3 box_max, vec3 center, vec3 history) {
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

vec3 sample_history_catmull_rom(vec2 uv, vec2 rcp_size) {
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

    vec2 tex_pos0 = (tex_pos1 - 1.0) * rcp_size;
    vec2 tex_pos3 = (tex_pos1 + 2.0) * rcp_size;
    vec2 tex_pos12 = (tex_pos1 + offset12) * rcp_size;

    vec3 result = vec3(0.0);
    result += textureLod(u_history_color, vec2(tex_pos12.x, tex_pos0.y),  0.0).rgb * (w12.x * w0.y);
    result += textureLod(u_history_color, vec2(tex_pos0.x,  tex_pos12.y), 0.0).rgb * (w0.x  * w12.y);
    result += textureLod(u_history_color, vec2(tex_pos12.x, tex_pos12.y), 0.0).rgb * (w12.x * w12.y);
    result += textureLod(u_history_color, vec2(tex_pos3.x,  tex_pos12.y), 0.0).rgb * (w3.x  * w12.y);
    result += textureLod(u_history_color, vec2(tex_pos12.x, tex_pos3.y),  0.0).rgb * (w12.x * w3.y);

    float weight_sum = (w12.x * w0.y) + (w0.x * w12.y) + (w12.x * w12.y) + (w3.x * w12.y) + (w12.x * w3.y);
    return max(result / max(weight_sum, 1e-5), vec3(0.0));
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

    // 3x3 neighborhood variance clipping in Karis-tonemapped YCoCg space.
    vec3 m1 = vec3(0.0);
    vec3 m2 = vec3(0.0);
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            vec3 c = max(textureLod(u_current_color, v_uv + vec2(float(x), float(y)) * rcp, 0.0).rgb, vec3(0.0));
            vec3 ycocg = rgb_to_ycocg(tonemap_karis(c));
            m1 += ycocg;
            m2 += ycocg * ycocg;
        }
    }
    vec3 mu = m1 / 9.0;
    vec3 sigma = sqrt(max(m2 / 9.0 - mu * mu, vec3(0.0)));
    const float kGamma = 1.0;
    vec3 box_min = mu - kGamma * sigma;
    vec3 box_max = mu + kGamma * sigma;

    vec3 history_rgb = sample_history_catmull_rom(prev_uv, rcp);
    vec3 history_ycocg = rgb_to_ycocg(tonemap_karis(history_rgb));
    history_ycocg = clip_aabb(box_min, box_max, mu, history_ycocg);

    vec3 current_tm = tonemap_karis(current_rgb);
    vec3 history_tm = clamp(ycocg_to_rgb(history_ycocg), vec3(0.0), vec3(1.0));
    vec3 resolved_tm = mix(history_tm, current_tm, u_params.w);
    vec3 resolved_rgb = max(inv_tonemap_karis(resolved_tm), vec3(0.0));

    o_color = vec4(resolved_rgb, current_sample.a);
}
