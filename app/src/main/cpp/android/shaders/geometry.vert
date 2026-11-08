#version 450
// Coloured triangles in pixel coordinates (origin top-left, y down): lines, text, panels.

layout(push_constant) uniform Params {
    vec2 viewportSize;
} params;

layout(location = 0) in vec2 inPosition;
layout(location = 1) in vec4 inColor;
layout(location = 0) out vec4 vColor;

void main() {
    gl_Position = vec4(inPosition / params.viewportSize * 2.0 - 1.0, 0.0, 1.0);
    vColor = inColor;
}
