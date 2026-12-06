#version 300 es
precision highp float;

layout(location = 0) in vec2 a_pos; // Fullscreen quad in NDC [-1..+1]
out vec2 v_uv;

void main() {
    gl_Position = vec4(a_pos, 0.0, 1.0);
    v_uv = vec2(a_pos.x * 0.5 + 0.5, 0.5 - a_pos.y * 0.5);
}
