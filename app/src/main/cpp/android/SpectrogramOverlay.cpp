#include "SpectrogramOverlay.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "NoteNames.h"
#include "StrokeFont.h"

namespace pm {
namespace {

constexpr Color kLineBlack{0, 0, 0, 0.3f};
constexpr Color kLineWhite{1, 1, 1, 0.3f};
constexpr Color kLabelOutline{0, 0, 0, 1};
constexpr Color kLabelFill{0.7f, 0.7f, 0.7f, 1};

// The overlay is laid out in a "portrait" frame (pitch along y, B at the top, C at the
// bottom), exactly like the original after its +pi/2 rotation; this maps that frame to the
// screen. Portrait: identity. Landscape: rotated so pitch runs left (C) to right (B).
struct OverlayFrame {
    SpectrogramPlacement p;
    float width;   // portrait-frame width
    float height;  // portrait-frame height

    void toScreen(float x, float y, float& sx, float& sy) const {
        if (!p.rotated) {
            sx = p.x0 + x;
            sy = p.y0 + y;
        } else {
            // Portrait frame (x right, y down) rotated so its top (B) lands on the right
            // edge and its left edge (labels) lands at the top.
            sx = p.x0 + (height - y);
            sy = p.y0 + x;
        }
    }
};

void addFrameSegment(GeometryBatch& batch, const OverlayFrame& frame, float x0, float y0,
                     float x1, float y1, float width, Color color) {
    float sx0, sy0, sx1, sy1;
    frame.toScreen(x0 + 0.5f, y0 + 0.5f, sx0, sy0);
    frame.toScreen(x1 + 0.5f, y1 + 0.5f, sx1, sy1);
    batch.addSegment(sx0, sy0, sx1, sy1, width, color);
}

}  // namespace

void addSpectrogramOverlay(GeometryBatch& batch, const SpectrogramPlacement& placement,
                           const NoteTracker& tracker) {
    OverlayFrame frame{placement, placement.x1 - placement.x0, placement.y1 - placement.y0};
    if (placement.rotated) std::swap(frame.width, frame.height);
    const float w = frame.width;
    const float h = frame.height;

    // orig 0x7B2E4 constants.
    const float dim = std::min(w, h);
    const float unit = dim / 180.0f;
    const float thin = std::min(2.0f * unit, 8.0f);
    const float thick = 2.0f * thin;
    const float margin = std::ceil(2.0f * unit);
    const float fontPx = std::max(8.0f, std::trunc(12.0f * unit));
    const float leftX = margin + 12.0f * unit;
    const float bendX = margin + 20.0f * unit;
    const float rowHeight = h / 12.0f;
    const auto& offsets = tracker.centsOffsets();

    // 12 note lines; row 0 (top) is B, row 11 is C. Temperament cents bend the line.
    for (int row = 0; row < 12; ++row) {
        const float off = offsets[static_cast<size_t>(11 - row)];
        const float y0 = std::floor((row + 0.5f) * rowHeight);
        const float y1 = std::floor((row + 0.5f - off * 0.01f) * rowHeight);
        if (std::fabs(off) > 0.0f) {
            for (const auto& [width, color] : {std::pair{thick, kLineBlack}, std::pair{thin, kLineWhite}}) {
                addFrameSegment(batch, frame, leftX, y0, bendX, y1, width, color);
                addFrameSegment(batch, frame, bendX, y1, w, y1, width, color);
            }
        } else {
            addFrameSegment(batch, frame, leftX, y1, w, y1, thick, kLineBlack);
            addFrameSegment(batch, frame, leftX, y1, w, y1, thin, kLineWhite);
        }
    }

    // Labels: strongest octave of each pitch class, e.g. "C4#" (letter, octave, accidental).
    const float labelHeight = fontPx * 0.7f;  // cap height of the stroke font
    for (int row = 0; row < 12; ++row) {
        const TrackedNote note = tracker.strongestOfPitchClass(11 - row);
        if (note.midiNote < 0) continue;
        const std::string name = pitchClassName(note.midiNote % 12);
        const std::string label =
            name.substr(0, 1) + std::to_string(note.midiNote / 12 - 1) + name.substr(1);
        const float y = std::floor((row + 0.5f) * rowHeight) + std::floor(labelHeight * 0.5f);

        // Draw in screen space at the rotated anchor; the stroke font is always upright.
        float sx, sy;
        frame.toScreen(margin, y, sx, sy);
        if (placement.rotated) {
            // Upright text along the top edge: centre it on the line, below the edge.
            sx -= strokeTextWidth(label, labelHeight) * 0.5f;
            sy += labelHeight;
        }
        const float stroke = std::max(1.5f, labelHeight * 0.12f);
        addStrokeText(batch, label, sx, sy, {labelHeight, stroke * 2.2f, kLabelOutline});
        addStrokeText(batch, label, sx, sy, {labelHeight, stroke, kLabelFill});
    }
}

}  // namespace pm
