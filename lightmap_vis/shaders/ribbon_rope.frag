#version 300 es
precision highp float;

in vec4 v_color;
in vec2 v_uv;

out vec4 o_color;

void main() {
    // Soft cylindrical highlight across ribbon width (v_uv.y in [0..1])
    float crossShade = 0.84 + 0.24 * sin(clamp(v_uv.y, 0.0, 1.0) * 3.14159265);
    vec3 col = v_color.rgb * crossShade;
    o_color = vec4(col, v_color.a);
}
