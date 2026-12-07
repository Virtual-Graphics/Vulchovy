#version 460 core

in vec2 v_uv;
out vec4 f_color;

layout (binding = 0) uniform sampler2D u_texture;

layout (std140, binding = 1) uniform PerDrawBlock {
    mat4 u_model;
    vec4 u_color;
    vec4 u_uv_rect;
    vec2 u_flip;
    vec2 _pad;
};

void main() {
    vec2 uv = mix(v_uv, vec2(1.0) - v_uv, u_flip);
    uv = mix(u_uv_rect.xy, u_uv_rect.zw, uv);

    vec4 texel = texture(u_texture, uv);
    vec3 linear_texel = pow(max(texel.rgb, vec3(0.0)), vec3(2.2));
    vec3 linear_tint  = pow(max(u_color.rgb, vec3(0.0)), vec3(2.2));
    f_color = vec4(linear_texel * linear_tint, texel.a * u_color.a);
}
