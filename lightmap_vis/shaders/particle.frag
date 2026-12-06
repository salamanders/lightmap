#version 300 es
precision highp float;

in vec2 v_local;
in vec4 v_color;
in float v_kind;

out vec4 o_color;

void main() {
    float r = length(v_local);
    if (r > 1.0) discard;

    float mask = 0.0;
    vec3 col = v_color.rgb;
    if (v_kind < 0.5) {
        // Crisp soft snowflake disc with frosty core
        mask = smoothstep(1.0, 0.25, r);
    } else if (v_kind < 1.5) {
        // Warm fairy-light bulb: bright hot core + smooth ambient halo
        float core = smoothstep(0.42, 0.08, r);
        float halo = pow(max(0.0, 1.0 - r), 2.4) * 0.72;
        mask = clamp(core + halo, 0.0, 1.0);
        col = mix(col, vec3(1.0, 0.98, 0.92), core * 0.7);
    } else {
        // 4-point storybook star glint
        float ax = abs(v_local.x);
        float ay = abs(v_local.y);
        float crossStar = exp(-ax * 8.0) * exp(-ay * 1.8) + exp(-ay * 8.0) * exp(-ax * 1.8);
        float center = exp(-r * r * 14.0);
        mask = clamp(crossStar * 0.8 + center, 0.0, 1.0) * smoothstep(1.0, 0.7, r);
    }

    float a = mask * v_color.a;
    if (a < 0.01) discard;
    o_color = vec4(col * a, a);
}
