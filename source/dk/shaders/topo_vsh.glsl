#version 460
// Фон «Топографія»: трикутник на весь кадр, uv 0..1 (y — знизу вгору, як у старій OpenGL-версії)
layout (location = 0) out vec2 uv;

void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
