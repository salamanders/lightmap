#version 300 es
precision highp float;

// GPU Gray-Code stripe & lit/dark reference pattern generator for live scanning
// u_mode: 0 = solid dark/white (u_invert=0 -> #000000, u_invert=1 -> #FFFFFF)
//         1 = horizontal Gray-Code bitplane (u_bit in 0..9, 10 bits)
//         2 = vertical   Gray-Code bitplane (u_bit in 0..8, 9 bits)
uniform int u_mode;
uniform int u_bit;
uniform int u_invert;
uniform vec2 u_resolution;

in vec2 v_uv;
out vec4 o_color;

void main() {
    if (u_mode == 0) {
        float v = (u_invert != 0) ? 1.0 : 0.0;
        o_color = vec4(v, v, v, 1.0);
        return;
    }

    int bitVal = 0;
    if (u_mode == 1) {
        int px = int(clamp(floor(v_uv.x * u_resolution.x), 0.0, u_resolution.x - 1.0));
        int binIdx = (px * 1024) / int(u_resolution.x);
        int gray = binIdx ^ (binIdx >> 1);
        bitVal = (gray >> (9 - u_bit)) & 1;
    } else {
        int py = int(clamp(floor(v_uv.y * u_resolution.y), 0.0, u_resolution.y - 1.0));
        int binIdx = (py * 512) / int(u_resolution.y);
        int gray = binIdx ^ (binIdx >> 1);
        bitVal = (gray >> (8 - u_bit)) & 1;
    }

    if (u_invert != 0) bitVal = 1 - bitVal;
    float c = float(bitVal);
    o_color = vec4(c, c, c, 1.0);
}
