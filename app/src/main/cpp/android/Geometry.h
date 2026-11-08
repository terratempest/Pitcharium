// CPU-side batch of coloured triangles in pixel coordinates (origin top-left, y down).
#pragma once

#include <cmath>
#include <vector>

namespace pm {

struct Color {
    float r, g, b, a;
};

struct GeometryVertex {
    float x, y;
    float r, g, b, a;
};

struct GeometryPoint {
    float x, y;
    Color color;
};

class GeometryBatch {
public:
    void clear() { vertices_.clear(); }
    const std::vector<GeometryVertex>& vertices() const { return vertices_; }

    void addTriangle(float x0, float y0, float x1, float y1, float x2, float y2, Color c) {
        vertices_.push_back({x0, y0, c.r, c.g, c.b, c.a});
        vertices_.push_back({x1, y1, c.r, c.g, c.b, c.a});
        vertices_.push_back({x2, y2, c.r, c.g, c.b, c.a});
    }

    // A quad whose corners a-b-c-d go around its edge, with colours blended between them.
    void addQuad(const GeometryPoint& a, const GeometryPoint& b, const GeometryPoint& c,
                 const GeometryPoint& d) {
        addCorner(a);
        addCorner(b);
        addCorner(c);
        addCorner(a);
        addCorner(c);
        addCorner(d);
    }

    void addRect(float x0, float y0, float x1, float y1, Color c) {
        addTriangle(x0, y0, x1, y0, x1, y1, c);
        addTriangle(x0, y0, x1, y1, x0, y1, c);
    }

    // A segment drawn as a quad of the given width, with square caps.
    void addSegment(float x0, float y0, float x1, float y1, float width, Color c) {
        float dx = x1 - x0;
        float dy = y1 - y0;
        const float length = std::sqrt(dx * dx + dy * dy);
        const float half = width * 0.5f;
        if (length < 1e-6f) {
            addRect(x0 - half, y0 - half, x0 + half, y0 + half, c);
            return;
        }
        dx /= length;
        dy /= length;
        const float nx = -dy * half;
        const float ny = dx * half;
        x0 -= dx * half;
        y0 -= dy * half;
        x1 += dx * half;
        y1 += dy * half;
        addTriangle(x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, c);
        addTriangle(x0 + nx, y0 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny, c);
    }

private:
    void addCorner(const GeometryPoint& p) {
        vertices_.push_back({p.x, p.y, p.color.r, p.color.g, p.color.b, p.color.a});
    }

    std::vector<GeometryVertex> vertices_;
};

}  // namespace pm
