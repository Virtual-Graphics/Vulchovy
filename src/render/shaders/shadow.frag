#version 460 core

layout (location = 0) in vec2 v_uv;

layout (binding = 0) uniform sampler2D u_base_color_map;

layout (std140, binding = 1) uniform PerDrawBlock {
    mat4 u_model;
    vec4 u_alpha_params; // x = is_mask, y = alpha_cutoff, z = base_color_alpha
};

void main() {
    if (u_alpha_params.x > 0.5) {
        float alpha = texture(u_base_color_map, v_uv).a * u_alpha_params.z;
        if (alpha < u_alpha_params.y) {
            discard;
        }
    }
}
