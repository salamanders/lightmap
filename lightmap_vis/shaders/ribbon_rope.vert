#version 300 es
precision highp float;

// Procedural 2D geometry ribbon/rope/icicle/snow-pillow vertex
layout(location = 0) in vec2 a_pos;    // Projector pixels (x, y)
layout(location = 1) in vec4 a_color;  // RGBA
layout(location = 2) in vec2 a_uv;     // (along, across) for stripe/shimmer styling

uniform vec2 u_resolution;

out vec4 v_color;
out vec2 v_uv;

void main() {
    vec2 ndc = vec2(
        (a_pos.x / u_resolution.x) * 2.0 - 1.0,
        1.0 - (a_pos.y / u_resolution.y) * 2.0
    );
    gl_Position = vec4(ndc, 0.0, 1.0);
    v_color = a_color;
    v_uv = a_uv;
}
