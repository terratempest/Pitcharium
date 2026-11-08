#include "RadialScene.h"

#include <algorithm>
#include <cmath>

namespace pm {
namespace {

constexpr float kTwoPi = 6.283185307f;
constexpr float kFeatherPixels = 1.25f;  // width of the alpha fade that smooths edges
constexpr int kCircleSegments = 192;

constexpr Color kSurface{0x15 / 255.0f, 0x16 / 255.0f, 0x19 / 255.0f, 1.0f};
constexpr Color kCentre{0x0A / 255.0f, 0x0B / 255.0f, 0x0C / 255.0f, 1.0f};
constexpr Color kInTune{0x34 / 255.0f, 0xD3 / 255.0f, 0x99 / 255.0f, 1.0f};
constexpr Color kBorderIdle{0xD1 / 255.0f, 0xE4 / 255.0f, 0xFF / 255.0f, 0.25f};
constexpr Color kGaugeRing{1.0f, 1.0f, 1.0f, 0.05f};
constexpr Color kSpoke{1.0f, 1.0f, 1.0f, 0.08f};

Color transparent(Color c) { return {c.r, c.g, c.b, 0.0f}; }

Color hsv(float hue, float saturation, float value) {
    const auto channel = [&](float n) {
        const float k = std::fmod(n + hue * 6.0f, 6.0f);
        return value - value * saturation * std::clamp(std::min(k, 4.0f - k), 0.0f, 1.0f);
    };
    return {channel(5.0f), channel(3.0f), channel(1.0f), 1.0f};
}

Color paletteEntry(int index) {
    return hsv(static_cast<float>((index + 3) % 12) / 12.0f, 0.7f, 1.0f);
}

Color mix(Color a, Color b, float t) {
    return {a.r + t * (b.r - a.r), a.g + t * (b.g - a.g), a.b + t * (b.b - a.b), 1.0f};
}

void addRing(GeometryBatch& batch, float cx, float cy, float radius, float width, Color color) {
    const float half = width * 0.5f;
    const std::array<float, 4> radii{radius - half - kFeatherPixels, radius - half, radius + half,
                                     radius + half + kFeatherPixels};
    const std::array<Color, 4> colors{transparent(color), color, color, transparent(color)};
    for (int s = 0; s < kCircleSegments; ++s) {
        const float a0 = kTwoPi * static_cast<float>(s) / kCircleSegments;
        const float a1 = kTwoPi * static_cast<float>(s + 1) / kCircleSegments;
        const float c0 = std::cos(a0), s0 = std::sin(a0), c1 = std::cos(a1), s1 = std::sin(a1);
        for (size_t b = 0; b < 3; ++b) {
            batch.addQuad({cx + radii[b] * c0, cy + radii[b] * s0, colors[b]},
                          {cx + radii[b] * c1, cy + radii[b] * s1, colors[b]},
                          {cx + radii[b + 1] * c1, cy + radii[b + 1] * s1, colors[b + 1]},
                          {cx + radii[b + 1] * c0, cy + radii[b + 1] * s0, colors[b + 1]});
        }
    }
}

void addDisk(GeometryBatch& batch, float cx, float cy, float radius, Color color) {
    for (int s = 0; s < kCircleSegments; ++s) {
        const float a0 = kTwoPi * static_cast<float>(s) / kCircleSegments;
        const float a1 = kTwoPi * static_cast<float>(s + 1) / kCircleSegments;
        const float c0 = std::cos(a0), s0 = std::sin(a0), c1 = std::cos(a1), s1 = std::sin(a1);
        batch.addTriangle(cx, cy, cx + radius * c0, cy + radius * s0, cx + radius * c1,
                          cy + radius * s1, color);
    }
}

}  // namespace

RadialScene::RadialScene() {
    for (int row = 0; row < kBins; ++row) {
        // Same colours as the spectrogram shader: row r is pitch class r/32 - 0.5.
        const float phase = std::fmod(static_cast<float>(row) / 32.0f - 0.5f + 12.0f, 12.0f);
        const int base = static_cast<int>(phase);
        palette_[static_cast<size_t>(row)] =
            mix(paletteEntry(base), paletteEntry((base + 1) % 12), phase - static_cast<float>(base));
        const float angle = kTwoPi * static_cast<float>(row) / kBins - kTwoPi * 0.25f;
        cosine_[static_cast<size_t>(row)] = std::cos(angle);
        sine_[static_cast<size_t>(row)] = std::sin(angle);
    }
}

bool RadialScene::update(const float* column, float elapsedSeconds) {
    const float dt = std::clamp(elapsedSeconds, 0.0f, 0.05f);
    const float fast = 1.0f - std::exp(-dt / 0.035f);
    const float attack = 1.0f - std::exp(-dt / 0.05f);
    const float release = 1.0f - std::exp(-dt / 0.11f);
    bool moving = false;
    for (int i = 0; i < kBins; ++i) {
        const float target = column[(i + kBins - 1) % kBins] * 0.25f + column[i] * 0.5f +
                             column[(i + 1) % kBins] * 0.25f;
        float& current = brightness_[static_cast<size_t>(i)];
        if (!initialized_) {
            current = target;
            continue;
        }
        const float difference = target - current;
        const float amount =
            std::fabs(difference) > 0.35f ? fast : (difference >= 0.0f ? attack : release);
        current += difference * amount;
        moving = moving || std::fabs(difference) > 0.002f;
    }
    initialized_ = true;
    return moving;
}

void RadialScene::build(GeometryBatch& batch, float width, float height, float density,
                        bool inTune) const {
    const float cx = width * 0.5f;
    const float cy = height * 0.5f;
    const float minSide = std::min(width, height);
    const float innerRadius = minSide * 0.22f;
    const float maxLength = minSide * 0.12f;
    const float outlineHalf = 0.75f * density;

    batch.addRect(0.0f, 0.0f, width, height, kSurface);

    // The ring's points, then a smooth curve through them (Catmull-Rom as cubic Beziers).
    std::array<float, kBins> binX{}, binY{};
    for (size_t i = 0; i < kBins; ++i) {
        const float radius = innerRadius + maxLength * (0.10f + brightness_[i] * 0.90f);
        binX[i] = cx + radius * cosine_[i];
        binY[i] = cy + radius * sine_[i];
    }
    constexpr size_t kSteps = 4;
    constexpr size_t kPoints = kBins * kSteps;
    std::array<float, kPoints> px{}, py{}, nx{}, ny{};
    const auto bezier = [](float a, float b, float c, float d, float t) {
        const float u = 1.0f - t;
        return u * u * u * a + 3.0f * u * u * t * b + 3.0f * u * t * t * c + t * t * t * d;
    };
    for (size_t i = 0; i < kBins; ++i) {
        const size_t p0 = (i + kBins - 1) % kBins, p2 = (i + 1) % kBins, p3 = (i + 2) % kBins;
        const float c1x = binX[i] + (binX[p2] - binX[p0]) * 0.15f;
        const float c1y = binY[i] + (binY[p2] - binY[p0]) * 0.15f;
        const float c2x = binX[p2] - (binX[p3] - binX[i]) * 0.15f;
        const float c2y = binY[p2] - (binY[p3] - binY[i]) * 0.15f;
        for (size_t step = 0; step < kSteps; ++step) {
            const float t = static_cast<float>(step) / kSteps;
            px[i * kSteps + step] = bezier(binX[i], c1x, c2x, binX[p2], t);
            py[i * kSteps + step] = bezier(binY[i], c1y, c2y, binY[p2], t);
        }
    }
    // Normals keep the outline and fade even along steep spikes.
    for (size_t i = 0; i < kPoints; ++i) {
        const size_t previous = (i + kPoints - 1) % kPoints;
        const size_t next = (i + 1) % kPoints;
        const float tx = px[next] - px[previous];
        const float ty = py[next] - py[previous];
        const float length = std::max(std::sqrt(tx * tx + ty * ty), 1e-4f);
        // The curve runs clockwise on screen, so (ty, -tx) points outwards.
        nx[i] = ty / length;
        ny[i] = -tx / length;
    }

    const float insideRadius = innerRadius - 2.0f;
    const auto mixed = [&](size_t point) {
        const size_t bin = point / kSteps;
        return mix(palette_[bin], palette_[(bin + 1) % kBins],
                   static_cast<float>(point % kSteps) / kSteps);
    };
    const auto insideX = [&](size_t point) {
        const size_t bin = point / kSteps;
        const float t = static_cast<float>(point % kSteps) / kSteps;
        return cx + insideRadius * (cosine_[bin] + t * (cosine_[(bin + 1) % kBins] - cosine_[bin]));
    };
    const auto insideY = [&](size_t point) {
        const size_t bin = point / kSteps;
        const float t = static_cast<float>(point % kSteps) / kSteps;
        return cy + insideRadius * (sine_[bin] + t * (sine_[(bin + 1) % kBins] - sine_[bin]));
    };
    for (size_t i = 0; i < kPoints; ++i) {
        const size_t j = (i + 1) % kPoints;
        const Color ci = mixed(i);
        const Color cj = mixed(j);
        const float oix = px[i] + nx[i] * outlineHalf;
        const float oiy = py[i] + ny[i] * outlineHalf;
        const float ojx = px[j] + nx[j] * outlineHalf;
        const float ojy = py[j] + ny[j] * outlineHalf;
        batch.addQuad({insideX(i), insideY(i), ci}, {insideX(j), insideY(j), cj}, {ojx, ojy, cj},
                      {oix, oiy, ci});
        batch.addQuad({oix, oiy, ci}, {ojx, ojy, cj},
                      {ojx + nx[j] * kFeatherPixels, ojy + ny[j] * kFeatherPixels, transparent(cj)},
                      {oix + nx[i] * kFeatherPixels, oiy + ny[i] * kFeatherPixels, transparent(ci)});
    }

    // One spoke per semitone, through the centre of each note's arc.
    for (int s = 0; s < 12; ++s) {
        const size_t bin = static_cast<size_t>(16 + s * 32);
        batch.addSegment(cx + innerRadius * cosine_[bin], cy + innerRadius * sine_[bin],
                         cx + (innerRadius + maxLength) * cosine_[bin],
                         cy + (innerRadius + maxLength) * sine_[bin], density, kSpoke);
    }

    addDisk(batch, cx, cy, innerRadius, kCentre);
    addRing(batch, cx, cy, innerRadius, 2.0f * density, inTune ? kInTune : kBorderIdle);
    addRing(batch, cx, cy, innerRadius + maxLength, density, kGaugeRing);
}

}  // namespace pm
