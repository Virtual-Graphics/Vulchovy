#version 460 core

layout (std140, binding = 0) uniform GridBlock {
    mat4 u_view_proj;
    vec4 u_view_pos; // xyz = camera world position
    vec4 u_params;   // x = minor_step, y = major_step, z = grid_radius, w = fade_start
};

layout (location = 0) in vec3 v_world_pos;
layout (location = 0) out vec4 o_color;

// Ben Golus' Pristine Grid: box-filtered procedural grid coverage in UV space.
float pristine_grid(vec2 uv, vec2 line_width) {
    vec4 uv_ddxy     = vec4(dFdx(uv), dFdy(uv));
    vec2 uv_deriv    = vec2(length(uv_ddxy.xz), length(uv_ddxy.yw));
    bvec2 invert     = greaterThan(line_width, vec2(0.5));
    vec2 target_w    = mix(line_width, 1.0 - line_width, invert);
    vec2 draw_w      = clamp(target_w, uv_deriv, vec2(0.5));
    vec2 line_aa     = max(uv_deriv, vec2(1e-6)) * 1.5;
    vec2 grid_uv     = abs(fract(uv) * 2.0 - 1.0);
    grid_uv          = mix(1.0 - grid_uv, grid_uv, invert);
    vec2 grid2       = smoothstep(draw_w + line_aa, draw_w - line_aa, grid_uv);
    grid2           *= clamp(target_w / draw_w, 0.0, 1.0);
    grid2            = mix(grid2, target_w, clamp(uv_deriv * 2.0 - 1.0, 0.0, 1.0));
    grid2            = mix(grid2, 1.0 - grid2, invert);
    return mix(grid2.x, 1.0, grid2.y);
}

float axis_line(float coord, float line_width_world) {
    float deriv  = max(fwidth(coord), 1e-6);
    float draw_w = clamp(line_width_world, deriv, 1.0);
    float aa     = deriv * 1.5;
    float cov    = smoothstep(draw_w + aa, draw_w - aa, abs(coord) * 2.0);
    return cov * clamp(line_width_world / draw_w, 0.0, 1.0);
}

void main() {
    float minor_step  = max(u_params.x, 0.01);
    float major_step  = max(u_params.y, minor_step);
    float grid_radius = max(u_params.z, 10.0);
    float fade_start  = u_params.w;

    float minor_cov = pristine_grid(v_world_pos.xz / minor_step, vec2(0.02));
    float major_cov = pristine_grid(v_world_pos.xz / major_step, vec2(0.035 * (minor_step / major_step)));

    float x_axis = axis_line(v_world_pos.z, 0.045);
    float z_axis = axis_line(v_world_pos.x, 0.045);

    vec3 minor_col = vec3(0.32, 0.35, 0.40);
    vec3 major_col = vec3(0.48, 0.52, 0.60);
    vec3 x_col     = vec3(0.85, 0.25, 0.25);
    vec3 z_col     = vec3(0.25, 0.82, 0.35);

    float alpha = minor_cov * 0.28;
    vec3 color  = minor_col;

    float major_alpha = major_cov * 0.52;
    if (major_alpha > alpha) {
        color = mix(color, major_col, major_alpha);
        alpha = max(alpha, major_alpha);
    }

    if (x_axis > 0.001) {
        float a = x_axis * 0.85;
        color   = mix(color, x_col, clamp(a / max(alpha, a), 0.0, 1.0));
        alpha   = max(alpha, a);
    }
    if (z_axis > 0.001) {
        float a = z_axis * 0.85;
        color   = mix(color, z_col, clamp(a / max(alpha, a), 0.0, 1.0));
        alpha   = max(alpha, a);
    }

    float dist = length(v_world_pos.xz - u_view_pos.xz);
    float fade = 1.0 - smoothstep(fade_start, grid_radius * 0.96, dist);
    alpha *= fade;

    if (alpha <= 0.002) {
        discard;
    }

    o_color = vec4(color, alpha);
}
