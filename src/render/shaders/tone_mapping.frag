#version 460 core

layout (location = 0) in vec2 v_uv;
layout (location = 0) out vec4 o_color;

layout (binding = 0) uniform sampler2D u_hdr_color;
layout (binding = 1) uniform sampler2D u_bloom_map;

layout (std140, binding = 0) uniform ToneMappingUBO {
    vec4 u_params; // x = exposure, y = bloom_intensity, z = has_bloom, w = tonemap_enabled
};

vec3 aces_filmic(vec3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

void main() {
    vec3 hdr = max(texture(u_hdr_color, v_uv).rgb, vec3(0.0));
    vec3 mapped;
    if (u_params.w > 0.5) {
        if (u_params.z > 0.5) {
            hdr += texture(u_bloom_map, v_uv).rgb * u_params.y;
        }
        mapped = aces_filmic(hdr * u_params.x);
    } else {
        mapped = clamp(hdr, 0.0, 1.0);
    }
    vec3 gamma_corrected = pow(mapped, vec3(1.0 / 2.2));
    o_color = vec4(gamma_corrected, 1.0);
}
