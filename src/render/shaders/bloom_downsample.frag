#version 460 core

layout (location = 0) in vec2 v_uv;
layout (location = 0) out vec4 o_color;

layout (binding = 0) uniform sampler2D u_source;

layout (std140, binding = 0) uniform BloomParamsUBO {
    vec4 u_texel_size_and_params; // xy = 1 / src_size
};

void main() {
    vec2 t = u_texel_size_and_params.xy;

    vec3 a = texture(u_source, v_uv + vec2(-2.0,  2.0) * t).rgb;
    vec3 b = texture(u_source, v_uv + vec2( 0.0,  2.0) * t).rgb;
    vec3 c = texture(u_source, v_uv + vec2( 2.0,  2.0) * t).rgb;

    vec3 d = texture(u_source, v_uv + vec2(-2.0,  0.0) * t).rgb;
    vec3 e = texture(u_source, v_uv).rgb;
    vec3 f = texture(u_source, v_uv + vec2( 2.0,  0.0) * t).rgb;

    vec3 g = texture(u_source, v_uv + vec2(-2.0, -2.0) * t).rgb;
    vec3 h = texture(u_source, v_uv + vec2( 0.0, -2.0) * t).rgb;
    vec3 i = texture(u_source, v_uv + vec2( 2.0, -2.0) * t).rgb;

    vec3 j = texture(u_source, v_uv + vec2(-1.0,  1.0) * t).rgb;
    vec3 k = texture(u_source, v_uv + vec2( 1.0,  1.0) * t).rgb;
    vec3 l = texture(u_source, v_uv + vec2(-1.0, -1.0) * t).rgb;
    vec3 m = texture(u_source, v_uv + vec2( 1.0, -1.0) * t).rgb;

    vec3 downsample = e * 0.125;
    downsample += (a + c + g + i) * 0.03125;
    downsample += (b + d + f + h) * 0.0625;
    downsample += (j + k + l + m) * 0.125;
    o_color = vec4(downsample, 1.0);
}
