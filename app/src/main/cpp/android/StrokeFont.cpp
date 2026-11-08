#include "StrokeFont.h"

#include <cmath>
#include <initializer_list>

namespace pm {
namespace {

constexpr float kGridWidth = 4.0f;
constexpr float kGridHeight = 6.0f;
constexpr float kAdvance = 5.5f;   // grid units per character
constexpr float kBreak = -1.0f;    // polyline separator (x value)

struct Glyph {
    char ch;
    std::initializer_list<float> points;  // x, y pairs; (kBreak, 0) starts a new polyline
};

// Original glyph designs for this project.
const Glyph kGlyphs[] = {
    {'A', {0, 6, 2, 0, 4, 6, kBreak, 0, 0.67f, 4, 3.33f, 4}},
    {'B', {0, 6, 0, 0, 3, 0, 4, 1, 4, 2, 3, 3, 0, 3, kBreak, 0, 3, 3, 4, 4, 4, 5, 3, 6, 0, 6}},
    {'C', {4, 1, 3, 0, 1, 0, 0, 1, 0, 5, 1, 6, 3, 6, 4, 5}},
    {'D', {0, 0, 0, 6, 2.5f, 6, 4, 4.5f, 4, 1.5f, 2.5f, 0, 0, 0}},
    {'E', {4, 0, 0, 0, 0, 6, 4, 6, kBreak, 0, 0, 3, 3, 3}},
    {'F', {4, 0, 0, 0, 0, 6, kBreak, 0, 0, 3, 3, 3}},
    {'G', {4, 1, 3, 0, 1, 0, 0, 1, 0, 5, 1, 6, 3, 6, 4, 5, 4, 3.5f, 2, 3.5f}},
    {'H', {0, 0, 0, 6, kBreak, 0, 4, 0, 4, 6, kBreak, 0, 0, 3, 4, 3}},
    {'b', {0, 0, 0, 6, 2.5f, 6, 3.5f, 5, 3.5f, 4, 2.5f, 3, 0, 3}},
    {'c', {3.5f, 3.5f, 3, 3, 1, 3, 0, 4, 0, 5, 1, 6, 3, 6, 3.5f, 5.5f}},
    {'e', {0, 4.5f, 3.5f, 4.5f, 3.5f, 4, 2.5f, 3, 1, 3, 0, 4, 0, 5, 1, 6, 3, 6}},
    {'n', {0, 3, 0, 6, kBreak, 0, 0, 4, 1, 3, 2.5f, 3, 3.5f, 4, 3.5f, 6}},
    {'s', {3.5f, 3.3f, 1, 3, 0, 3.7f, 0.5f, 4.4f, 3, 4.6f, 3.5f, 5.3f, 2.5f, 6, 0, 5.8f}},
    {'t', {1.5f, 1, 1.5f, 5.5f, 2, 6, 3, 6, kBreak, 0, 0, 3, 3, 3}},
    {'z', {0, 3, 3.5f, 3, 0, 6, 3.5f, 6}},
    {'#', {1.5f, 0.5f, 1.5f, 5.5f, kBreak, 0, 3, 0.5f, 3, 5.5f, kBreak, 0, 0.3f, 2, 4,
           2, kBreak, 0, 0.3f, 4, 4, 4}},
    {'+', {2, 1.5f, 2, 4.5f, kBreak, 0, 0.5f, 3, 3.5f, 3}},
    {'-', {0.5f, 3, 3.5f, 3}},
    {'.', {1.75f, 5.6f, 1.75f, 6}},
    {'0', {1, 0, 3, 0, 4, 1, 4, 5, 3, 6, 1, 6, 0, 5, 0, 1, 1, 0}},
    {'1', {1, 1, 2, 0, 2, 6, kBreak, 0, 1, 6, 3, 6}},
    {'2', {0, 1, 1, 0, 3, 0, 4, 1, 4, 2, 0, 6, 4, 6}},
    {'3', {0, 1, 1, 0, 3, 0, 4, 1, 4, 2, 3, 3, 1.5f, 3, kBreak, 0, 3, 3, 4, 4, 4, 5, 3, 6, 1,
           6, 0, 5}},
    {'4', {3, 6, 3, 0, 0, 4, 4, 4}},
    {'5', {4, 0, 0, 0, 0, 3, 3, 3, 4, 4, 4, 5, 3, 6, 0, 6}},
    {'6', {3.5f, 0, 1, 0, 0, 1, 0, 5, 1, 6, 3, 6, 4, 5, 4, 4, 3, 3, 0, 3}},
    {'7', {0, 0, 4, 0, 1.5f, 6}},
    {'8', {1, 0, 3, 0, 4, 1, 4, 2, 3, 3, 1, 3, 0, 2, 0, 1, 1, 0, kBreak, 0, 1, 3, 0, 4, 0, 5,
           1, 6, 3, 6, 4, 5, 4, 4, 3, 3}},
    {'9', {4, 3, 1, 3, 0, 2, 0, 1, 1, 0, 3, 0, 4, 1, 4, 5, 3, 6, 0.5f, 6}},
};

const Glyph* findGlyph(char ch) {
    for (const Glyph& glyph : kGlyphs) {
        if (glyph.ch == ch) return &glyph;
    }
    return nullptr;
}

}  // namespace

float strokeTextWidth(std::string_view text, float height) {
    if (text.empty()) return 0.0f;
    const float unit = height / kGridHeight;
    return (static_cast<float>(text.size() - 1) * kAdvance + kGridWidth) * unit;
}

void addStrokeText(GeometryBatch& batch, std::string_view text, float x, float y,
                   const TextStyle& style, TextAlign align) {
    const float unit = style.height / kGridHeight;
    const float width = strokeTextWidth(text, style.height);
    float originX = x;
    if (align == TextAlign::Center) originX -= width * 0.5f;
    if (align == TextAlign::Right) originX -= width;
    const float originY = y - style.height;  // glyph grid top

    float penX = originX;
    for (char ch : text) {
        if (const Glyph* glyph = findGlyph(ch)) {
            const float* p = glyph->points.begin();
            const size_t count = glyph->points.size();
            bool havePrevious = false;
            float prevX = 0.0f;
            float prevY = 0.0f;
            for (size_t i = 0; i + 1 < count; i += 2) {
                if (p[i] == kBreak) {
                    havePrevious = false;
                    continue;
                }
                const float px = penX + p[i] * unit;
                const float py = originY + p[i + 1] * unit;
                if (havePrevious) {
                    batch.addSegment(prevX, prevY, px, py, style.strokeWidth, style.color);
                }
                prevX = px;
                prevY = py;
                havePrevious = true;
            }
        }
        penX += kAdvance * unit;
    }
}

}  // namespace pm
