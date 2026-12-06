#version 300 es
precision highp float;

// Base unit quad vertex in [-0.5, +0.5]
layout(location = 0) in vec2 a_quad;

// Per-instance 2.5D storybook puppet/prop quad attributes
layout(location = 1) in vec2  i_pos;      // Projector pixel center (x, y)
layout(location = 2) in vec2  i_size;     // Width, height in projector pixels
layout(location = 3) in float i_angle;    // Rotation in radians
layout(location = 4) in vec4  i_uv_rect;  // (u0, v0, u1, v1) inside atlas layer
layout(location = 5) in vec4  i_tint;     // RGBA multiplier (r,g,b,alpha)
layout(location = 6) in uint  i_layer;    // Atlas layer index [0..4] in GL_TEXTURE_2D_ARRAY
layout(location = 7) in float i_rim;      // Nighttime projection warm rim-boost [0..1]

uniform vec2 u_resolution;

out vec2 v_uv;
out vec4 v_tint;
out float v_rim;
flat out uint v_layer;

void main() {
    float c = cos(i_angle);
    float s = sin(i_angle);
    vec2 local = a_quad * i_size;
    vec2 rot = vec2(local.x * c - local.y * s, local.x * s + local.y * c);
    vec2 px = i_pos + rot;

    // Convert projector pixel coords (0,0 top-left .. W,H bottom-right) to NDC
    vec2 ndc = vec2(
        (px.x / u_resolution.x) * 2.0 - 1.0,
        1.0 - (px.y / u_resolution.y) * 2.0
    );
    gl_Position = vec4(ndc, 0.0, 1.0);

    vec2 t = a_quad + 0.5; // [0..1]
    v_uv = mix(i_uv_rect.xy, i_uv_rect.zw, t);
    v_tint = i_tint;
    v_rim = i_rim;
    v_layer = i_layer;
}
