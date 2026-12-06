#version 300 es
precision highp float;

layout(location = 0) in vec2 a_quad;     // [-0.5, +0.5]
layout(location = 1) in vec2 i_pos;      // Projector pixels
layout(location = 2) in float i_radius;  // Radius in pixels
layout(location = 3) in vec4 i_color;    // RGBA
layout(location = 4) in float i_kind;    // 0 = soft snowflake, 1 = glowing fairy bulb / halo, 2 = 4-pt star sparkle

uniform vec2 u_resolution;

out vec2 v_local;
out vec4 v_color;
out float v_kind;

void main() {
    vec2 px = i_pos + a_quad * (i_radius * 2.0);
    vec2 ndc = vec2(
        (px.x / u_resolution.x) * 2.0 - 1.0,
        1.0 - (px.y / u_resolution.y) * 2.0
    );
    gl_Position = vec4(ndc, 0.0, 1.0);
    v_local = a_quad * 2.0; // [-1..+1]
    v_color = i_color;
    v_kind = i_kind;
}
