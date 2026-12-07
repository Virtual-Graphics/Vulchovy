#version 460 core

layout (location = 0) in vec2 v_uv;
layout (location = 0) out vec4 o_color;

layout (binding = 0) uniform sampler2D u_source;

layout (std140, binding = 0) uniform BloomParamsUBO {
    vec4 u_texel_size_and_params; // xy = 1 / src_size
};

void main() {
    vec2 t = u_texel_size_and_params.xy;

    vec3 a = texture(u_source, v_uv + vec2(-1.0,  1.0) * t).rgb;
    vec3 b = texture(u_source, v_uv + vec2( 0.0,  1.0) * t).rgb;
    vec3 c = texture(u_source, v_uv + vec2( 1.0,  1.0) * t).rgb;

    vec3 d = texture(u_source, v_uv + vec2(-1.0,  0.0) * t).rgb;
    vec3 e = texture(u_source, v_uv).rgb;
    vec3 f = texture(u_source, v_uv + vec2( 1.0,  0.0) * t).rgb;

    vec3 g = texture(u_source, v_uv + vec2(-1.0, -1.0) * t).rgb;
    vec3 h = texture(u_source, v_uv + vec2( 0.0, -1.0) * t).rgb;
    vec3 i = texture(u_source, v_uv + vec2( 1.0, -1.0) * t).rgb;

    vec3 upsample = e * 4.0;
    upsample += (b + d + f + h) * 2.0;
    upsample += (a + c + g + i);
    o_color = vec4(upsample * (1.0 / 16.0), 1.0);
}
