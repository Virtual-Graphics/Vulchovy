#version 460 core

layout (location = 0) in vec4 v_color;
layout (location = 1) in vec2 v_uv;
layout (location = 2) flat in float v_tex_index;
layout (location = 3) flat in float v_mode;
layout (location = 4) flat in float v_px_range;

layout (location = 0) out vec4 f_color;

layout (binding = 0) uniform sampler2D u_textures[16];

vec4 sample_ui_texture(int idx, vec2 uv) {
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

vec2 texture_size_of(int idx) {
    switch (idx) {
        case 0:  return vec2(textureSize(u_textures[0],  0));
        case 1:  return vec2(textureSize(u_textures[1],  0));
        case 2:  return vec2(textureSize(u_textures[2],  0));
        case 3:  return vec2(textureSize(u_textures[3],  0));
        case 4:  return vec2(textureSize(u_textures[4],  0));
        case 5:  return vec2(textureSize(u_textures[5],  0));
        case 6:  return vec2(textureSize(u_textures[6],  0));
        case 7:  return vec2(textureSize(u_textures[7],  0));
        case 8:  return vec2(textureSize(u_textures[8],  0));
        case 9:  return vec2(textureSize(u_textures[9],  0));
        case 10: return vec2(textureSize(u_textures[10], 0));
        case 11: return vec2(textureSize(u_textures[11], 0));
        case 12: return vec2(textureSize(u_textures[12], 0));
        case 13: return vec2(textureSize(u_textures[13], 0));
        case 14: return vec2(textureSize(u_textures[14], 0));
        default: return vec2(textureSize(u_textures[15], 0));
    }
}

float median(float r, float g, float b) {
    return max(min(r, g), min(max(r, g), b));
}

void main() {
    int slot = clamp(int(v_tex_index + 0.5), 0, 15);
    vec4 texel = sample_ui_texture(slot, v_uv);

    if (v_mode > 0.5) {
        // MSDF mode (reserved for msdf-atlas-gen atlases).
        float sd = median(texel.r, texel.g, texel.b);
        vec2 unit_range = vec2(v_px_range) / max(texture_size_of(slot), vec2(1.0));
        vec2 screen_tex_size = vec2(1.0) / max(fwidth(v_uv), vec2(1e-6));
        float screen_px_range = max(0.5 * dot(unit_range, screen_tex_size), 1.0);
        float alpha = clamp(screen_px_range * (sd - 0.5) + 0.5, 0.0, 1.0);
        f_color = vec4(v_color.rgb, v_color.a * alpha);
    } else {
        f_color = texel * v_color;
    }
}
