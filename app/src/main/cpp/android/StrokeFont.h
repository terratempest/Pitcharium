// A small vector stroke font for labels and the readout, drawn as thick line segments.
// Glyphs are designed on a 4 x 6 grid (y down). Supported: A-H, b c e n s t z, 0-9, # + - . space.
#pragma once

#include <string_view>

#include "Geometry.h"

namespace pm {

enum class TextAlign { Left, Center, Right };

struct TextStyle {
    float height;       // cap height in pixels
    float strokeWidth;  // pixels
    Color color;
};

// Width in pixels of `text` at the given cap height.
float strokeTextWidth(std::string_view text, float height);

// Draws `text` with its baseline at y and its left edge (or centre / right edge) at x.
void addStrokeText(GeometryBatch& batch, std::string_view text, float x, float y,
                   const TextStyle& style, TextAlign align = TextAlign::Left);

}  // namespace pm
