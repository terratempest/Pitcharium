#version 450
// Pitch Spectrogram quad (orig 0xD45DC). Draws a 4-vertex triangle strip covering the view.
// Scrolling is a texture-coordinate offset on a repeating texture, as in the original.

layout(push_constant) uniform Params {
    vec4 rectNdc;     // x0, y0, x1, y1 in normalized device coordinates (y down)
    vec4 scroll;      // x: oldest column / 256, y: 1 if rotated (landscape), z,w unused
} params;

layout(location = 0) out vec2 vTexCoord;  // x: time (repeat), y: pitch row 0..1, 0 = lowest

void main() {
    vec2 corner = vec2(float(gl_VertexIndex & 1), float(gl_VertexIndex >> 1));  // 0..1, y down
    gl_Position = vec4(mix(params.rectNdc.xy, params.rectNdc.zw, corner), 0.0, 1.0);

    if (params.scroll.y < 0.5) {
        // Portrait: time runs left (oldest) to right (newest); pitch runs bottom to top.
        vTexCoord = vec2(params.scroll.x + corner.x, 1.0 - corner.y);
    } else {
        // Landscape (orig 0x7B974 rotates by +pi/2): time runs top to bottom (newest at the
        // bottom) and pitch runs left to right.
        vTexCoord = vec2(params.scroll.x + corner.y, corner.x);
    }
}
