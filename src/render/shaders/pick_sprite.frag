#version 460 core

in vec2 v_uv;
layout (location = 0) out uint o_entity_id;

layout (binding = 0) uniform sampler2D u_texture;

layout (std140, binding = 1) uniform PerDrawBlock {
    mat4  u_model;
    vec4  u_color;
    vec4  u_uv_rect;
    vec2  u_flip;
    uvec2 u_entity_id;
};

void main() {
    vec2 uv = mix(v_uv, vec2(1.0) - v_uv, u_flip);
    uv = mix(u_uv_rect.xy, u_uv_rect.zw, uv);

    vec4 texel = texture(u_texture, uv) * u_color;
    if (texel.a <= 0.01) {
        discard;
    }
    o_entity_id = u_entity_id.x;
}
