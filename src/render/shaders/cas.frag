#version 460 core

layout (location = 0) in vec2 v_uv;
layout (location = 0) out vec4 o_color;

layout (binding = 0) uniform sampler2D u_ldr_color;

layout (std140, binding = 0) uniform CASUBO {
    vec4 u_params; // xy = 1.0 / width, 1.0 / height, z = sharpness [0, 1]
};

void main() {
    vec2 rcp = u_params.xy;
    vec4 center = textureLod(u_ldr_color, v_uv, 0.0);
    float sharpness = clamp(u_params.z, 0.0, 1.0);
    if (sharpness <= 0.0) {
        o_color = center;
        return;
    }

    // 3x3 neighborhood:
    // a b c
    // d e f
    // g h i
    vec3 a = textureLod(u_ldr_color, v_uv + vec2(-rcp.x,  rcp.y), 0.0).rgb;
    vec3 b = textureLod(u_ldr_color, v_uv + vec2( 0.0,    rcp.y), 0.0).rgb;
    vec3 c = textureLod(u_ldr_color, v_uv + vec2( rcp.x,  rcp.y), 0.0).rgb;
    vec3 d = textureLod(u_ldr_color, v_uv + vec2(-rcp.x,  0.0  ), 0.0).rgb;
    vec3 e = center.rgb;
    vec3 f = textureLod(u_ldr_color, v_uv + vec2( rcp.x,  0.0  ), 0.0).rgb;
    vec3 g = textureLod(u_ldr_color, v_uv + vec2(-rcp.x, -rcp.y), 0.0).rgb;
    vec3 h = textureLod(u_ldr_color, v_uv + vec2( 0.0,   -rcp.y), 0.0).rgb;
    vec3 i = textureLod(u_ldr_color, v_uv + vec2( rcp.x, -rcp.y), 0.0).rgb;

    // Soft min and max (AMD FidelityFX CAS, cross-weighted).
    vec3 min_rgb  = min(min(min(d, e), min(f, b)), h);
    vec3 min_rgb2 = min(min(min_rgb, min(a, c)), min(g, i));
    min_rgb += min_rgb2;

    vec3 max_rgb  = max(max(max(d, e), max(f, b)), h);
    vec3 max_rgb2 = max(max(max_rgb, max(a, c)), max(g, i));
    max_rgb += max_rgb2;

    vec3 rcp_max = 1.0 / max(max_rgb, vec3(1e-5));
    vec3 amp_rgb = sqrt(clamp(min(min_rgb, 2.0 - max_rgb) * rcp_max, vec3(0.0), vec3(1.0)));

    float peak = -sharpness * 0.2;
    vec3 w = amp_rgb * peak;
    vec3 rcp_weight = 1.0 / (1.0 + 4.0 * w);

    vec3 sharpened = clamp((((b + d) + (f + h)) * w + e) * rcp_weight, vec3(0.0), vec3(1.0));
    o_color = vec4(sharpened, center.a);
}
