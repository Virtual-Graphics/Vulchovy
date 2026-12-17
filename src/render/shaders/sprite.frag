#version 460 core

layout (location = 0) in vec4 v_color;
layout (location = 1) in vec2 v_uv;
layout (location = 2) flat in float v_tex_index;

layout (location = 0) out vec4 f_color;

layout (binding = 0) uniform sampler2D u_textures[16];

vec4 sample_sprite_texture(int idx, vec2 uv) {
    switch (idx) {
        case 0:  return texture(u_textures[0],  uv);
        case 1:  return texture(u_textures[1],  uv);
        case 2:  return texture(u_textures[2],  uv);
        case 3:  return texture(u_textures[3],  uv);
        case 4:  return texture(u_textures[4],  uv);
        case 5:  return texture(u_textures[5],  uv);
        case 6:  return texture(u_textures[6],  uv);
        case 7:  return texture(u_textures[7],  uv);
        case 8:  return texture(u_textures[8],  uv);
        case 9:  return texture(u_textures[9],  uv);
        case 10: return texture(u_textures[10], uv);
        case 11: return texture(u_textures[11], uv);
        case 12: return texture(u_textures[12], uv);
        case 13: return texture(u_textures[13], uv);
        case 14: return texture(u_textures[14], uv);
        default: return texture(u_textures[15], uv);
    }
}

void main() {
    int slot = clamp(int(v_tex_index + 0.5), 0, 15);
    vec4 texel = sample_sprite_texture(slot, v_uv);
    f_color = texel * v_color;
}
