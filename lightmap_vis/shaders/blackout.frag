#version 300 es
precision highp float;

uniform sampler2D u_blackout_mask; // 1920x1080 R8: 1.0 = strict #000000 (window_pane + sky_void)
in vec2 v_uv;
out vec4 o_color;

void main() {
    float m = texture(u_blackout_mask, v_uv).r;
    // Enforce absolute #000000 blackout everywhere m > 0.05 with crisp anti-aliased outer edge
    float alpha = smoothstep(0.05, 0.45, m);
    if (alpha < 0.004) discard;
    o_color = vec4(0.0, 0.0, 0.0, alpha);
}
