#version 460 core

layout (location = 0) in vec2 v_uv;
layout (location = 0) out vec4 o_color;

layout (binding = 0) uniform sampler2D u_ldr_color;

layout (std140, binding = 0) uniform FXAAUBO {
    vec4 u_inv_resolution; // xy = 1.0 / width, 1.0 / height
};

const float kEdgeThreshold    = 0.166;
const float kEdgeThresholdMin = 0.0833;
const float kSubpixQuality    = 0.75;
const int   kSearchSteps      = 12;

float rgb_luma(vec3 rgb) {
    return dot(rgb, vec3(0.299, 0.587, 0.114));
}

float sample_luma(vec2 uv) {
    return rgb_luma(textureLod(u_ldr_color, uv, 0.0).rgb);
}

void main() {
    vec4 center_sample = textureLod(u_ldr_color, v_uv, 0.0);
    vec2 rcp = u_inv_resolution.xy;

    float luma_c = rgb_luma(center_sample.rgb);
    float luma_n = sample_luma(v_uv + vec2(0.0,  rcp.y));
    float luma_s = sample_luma(v_uv + vec2(0.0, -rcp.y));
    float luma_e = sample_luma(v_uv + vec2( rcp.x, 0.0));
    float luma_w = sample_luma(v_uv + vec2(-rcp.x, 0.0));

    float luma_min = min(luma_c, min(min(luma_n, luma_s), min(luma_e, luma_w)));
    float luma_max = max(luma_c, max(max(luma_n, luma_s), max(luma_e, luma_w)));
    float luma_range = luma_max - luma_min;

    if (luma_range < max(kEdgeThresholdMin, luma_max * kEdgeThreshold)) {
        o_color = center_sample;
        return;
    }

    float luma_nw = sample_luma(v_uv + vec2(-rcp.x,  rcp.y));
    float luma_ne = sample_luma(v_uv + vec2( rcp.x,  rcp.y));
    float luma_sw = sample_luma(v_uv + vec2(-rcp.x, -rcp.y));
    float luma_se = sample_luma(v_uv + vec2( rcp.x, -rcp.y));

    float luma_ns = luma_n + luma_s;
    float luma_ew = luma_e + luma_w;
    float luma_n_corners = luma_nw + luma_ne;
    float luma_s_corners = luma_sw + luma_se;
    float luma_e_corners = luma_ne + luma_se;
    float luma_w_corners = luma_nw + luma_sw;

    float edge_h = abs(-2.0 * luma_w + luma_w_corners) +
                   abs(-2.0 * luma_c + luma_ns) * 2.0 +
                   abs(-2.0 * luma_e + luma_e_corners);
    float edge_v = abs(-2.0 * luma_n + luma_n_corners) +
                   abs(-2.0 * luma_c + luma_ew) * 2.0 +
                   abs(-2.0 * luma_s + luma_s_corners);
    bool is_horizontal = edge_h >= edge_v;

    float luma1 = is_horizontal ? luma_s : luma_w;
    float luma2 = is_horizontal ? luma_n : luma_e;
    float grad1 = luma1 - luma_c;
    float grad2 = luma2 - luma_c;
    bool is_1_steepest = abs(grad1) >= abs(grad2);

    float grad_scaled = 0.25 * max(abs(grad1), abs(grad2));
    float step_len = is_horizontal ? rcp.y : rcp.x;
    float luma_local_avg = 0.0;
    if (is_1_steepest) {
        step_len = -step_len;
        luma_local_avg = 0.5 * (luma1 + luma_c);
    } else {
        luma_local_avg = 0.5 * (luma2 + luma_c);
    }

    vec2 current_uv = v_uv;
    if (is_horizontal) {
        current_uv.y += step_len * 0.5;
    } else {
        current_uv.x += step_len * 0.5;
    }

    vec2 offset = is_horizontal ? vec2(rcp.x, 0.0) : vec2(0.0, rcp.y);
    vec2 uv1 = current_uv - offset;
    vec2 uv2 = current_uv + offset;

    float luma_end1 = sample_luma(uv1) - luma_local_avg;
    float luma_end2 = sample_luma(uv2) - luma_local_avg;
    bool reached1 = abs(luma_end1) >= grad_scaled;
    bool reached2 = abs(luma_end2) >= grad_scaled;
    bool reached_both = reached1 && reached2;

    if (!reached1) uv1 -= offset;
    if (!reached2) uv2 += offset;

    if (!reached_both) {
        const float kStepMul[12] = float[12](1.0, 1.0, 1.0, 1.0, 1.0, 1.5, 2.0, 2.0, 2.0, 2.0, 4.0, 8.0);
        for (int i = 2; i < kSearchSteps; ++i) {
            if (!reached1) luma_end1 = sample_luma(uv1) - luma_local_avg;
            if (!reached2) luma_end2 = sample_luma(uv2) - luma_local_avg;
            reached1 = abs(luma_end1) >= grad_scaled;
            reached2 = abs(luma_end2) >= grad_scaled;
            reached_both = reached1 && reached2;
            if (!reached1) uv1 -= offset * kStepMul[i];
            if (!reached2) uv2 += offset * kStepMul[i];
            if (reached_both) break;
        }
    }

    float dist1 = is_horizontal ? (v_uv.x - uv1.x) : (v_uv.y - uv1.y);
    float dist2 = is_horizontal ? (uv2.x - v_uv.x) : (uv2.y - v_uv.y);
    bool is_dir1 = dist1 < dist2;
    float dist_final = min(dist1, dist2);
    float edge_thickness = dist1 + dist2;
    float pixel_offset = -dist_final / max(edge_thickness, 0.0001) + 0.5;

    bool is_luma_center_smaller = luma_c < luma_local_avg;
    bool correct_variation = ((is_dir1 ? luma_end1 : luma_end2) < 0.0) != is_luma_center_smaller;
    float final_offset = correct_variation ? pixel_offset : 0.0;

    float luma_avg = (1.0 / 12.0) * (2.0 * (luma_ns + luma_ew) + luma_n_corners + luma_s_corners);
    float subpix_offset1 = clamp(abs(luma_avg - luma_c) / luma_range, 0.0, 1.0);
    float subpix_offset2 = (-2.0 * subpix_offset1 + 3.0) * subpix_offset1 * subpix_offset1;
    float subpix_final = subpix_offset2 * subpix_offset2 * kSubpixQuality;

    final_offset = max(final_offset, subpix_final);

    vec2 final_uv = v_uv;
    if (is_horizontal) {
        final_uv.y += final_offset * step_len;
    } else {
        final_uv.x += final_offset * step_len;
    }

    o_color = vec4(textureLod(u_ldr_color, final_uv, 0.0).rgb, center_sample.a);
}
