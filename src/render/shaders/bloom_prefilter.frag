#version 460 core

layout (location = 0) in vec2 v_uv;
layout (location = 0) out vec4 o_color;

layout (binding = 0) uniform sampler2D u_source;

layout (std140, binding = 0) uniform BloomParamsUBO {
    vec4 u_texel_size_and_params; // xy = 1 / src_size, z = threshold, w = knee
};

float luminance(vec3 c) {
    return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

vec3 karis_sample(vec2 uv, vec2 texel) {
    vec3 a = texture(u_source, uv + vec2(-0.5, -0.5) * texel).rgb;
    vec3 b = texture(u_source, uv + vec2( 0.5, -0.5) * texel).rgb;
    vec3 c = texture(u_source, uv + vec2(-0.5,  0.5) * texel).rgb;
    vec3 d = texture(u_source, uv + vec2( 0.5,  0.5) * texel).rgb;
    float wa = 1.0 / (1.0 + luminance(a));
    float wb = 1.0 / (1.0 + luminance(b));
    float wc = 1.0 / (1.0 + luminance(c));
    float wd = 1.0 / (1.0 + luminance(d));
    return (a * wa + b * wb + c * wc + d * wd) / max(wa + wb + wc + wd, 1e-5);
}

void main() {
    vec2 texel = u_texel_size_and_params.xy;
    float threshold = u_texel_size_and_params.z;
    float knee = max(u_texel_size_and_params.w, 1e-4);

    vec3 color = pow(max(karis_sample(v_uv, texel), vec3(0.0)), vec3(2.2));
    float br = max(color.r, max(color.g, color.b));
    float soft = clamp(br - threshold + knee, 0.0, 2.0 * knee);
    soft = (soft * soft) / (4.0 * knee + 1e-5);
    float contrib = max(soft, br - threshold) / max(br, 1e-5);
    o_color = vec4(color * max(contrib, 0.0), 1.0);
}
