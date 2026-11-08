#version 450
// Colours the stored intensity with the pitch-class palette.
// orig 0xD481C: row i has colour(i/32 - 0.5); orig 0x46BB4 blends neighbouring palette
// entries; orig palette (0x54B10 stage): hue ((k+3) % 12) / 12, saturation 0.7, value 1.

layout(binding = 0) uniform sampler2D intensityTexture;  // R8, 256 x 384, U repeats

layout(location = 0) in vec2 vTexCoord;
layout(location = 0) out vec4 outColor;

const float kRows = 384.0;
const float kBinsPerSemitone = 32.0;

vec3 hsvToRgb(float h, float s, float v) {
    vec3 k = mod(vec3(5.0, 3.0, 1.0) + h * 6.0, 6.0);
    return v - v * s * clamp(min(k, 4.0 - k), 0.0, 1.0);
}

vec3 paletteEntry(float index) {
    return hsvToRgb(mod(index + 3.0, 12.0) / 12.0, 0.7, 1.0);
}

void main() {
    float intensity = texture(intensityTexture, vTexCoord).r;

    float row = vTexCoord.y * kRows - 0.5;
    float pitchClass = mod(row / kBinsPerSemitone - 0.5, 12.0);
    float lower = floor(pitchClass);
    vec3 colour = mix(paletteEntry(lower), paletteEntry(mod(lower + 1.0, 12.0)),
                      pitchClass - lower);

    outColor = vec4(colour * intensity, 1.0);
}
