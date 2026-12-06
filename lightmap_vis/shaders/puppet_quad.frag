#version 300 es
precision highp float;
precision highp sampler2DArray;

uniform sampler2DArray u_atlases;

in vec2 v_uv;
in vec4 v_tint;
in float v_rim;
flat in uint v_layer;

out vec4 o_color;

void main() {
    vec4 tex = texture(u_atlases, vec3(v_uv, float(v_layer)));
    float a = tex.a * v_tint.a;
    if (a < 0.04) discard;

    // High-contrast storybook projection shading: keep colors vivid and add a
    // subtle warm rim lift near the sprite silhouette so characters read cleanly
    // on brick, olive siding, and pine needles from across the street.
    vec3 col = tex.rgb * v_tint.rgb;
    float edgeSoft = smoothstep(0.10, 0.65, tex.a) * (1.0 - smoothstep(0.65, 0.96, tex.a));
    col += vec3(1.0, 0.90, 0.68) * edgeSoft * v_rim * 0.45;
    o_color = vec4(col, a);
}
