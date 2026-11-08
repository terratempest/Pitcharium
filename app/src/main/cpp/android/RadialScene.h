// The Radial chroma ring: one octave around a circle, spikes where the newest spectrogram column
// is bright. A Pitcharium view (the original has no equivalent). Render thread only.
#pragma once

#include <array>

#include "Geometry.h"
#include "PitchConstants.h"

namespace pm {

class RadialScene {
public:
    RadialScene();

    // Forgets the smoothed ring, so the next update starts from the column itself.
    void reset() { initialized_ = false; }

    // Smooths towards `column` (kPitchClassBins values, 0..1). Returns true while still moving.
    bool update(const float* column, float elapsedSeconds);

    // `density` is pixels per dp. `inTune` selects the green border around the centre.
    void build(GeometryBatch& batch, float width, float height, float density, bool inTune) const;

private:
    static constexpr int kBins = kPitchClassBins;

    std::array<float, kBins> brightness_{};
    std::array<Color, kBins> palette_{};
    std::array<float, kBins> cosine_{};
    std::array<float, kBins> sine_{};
    bool initialized_ = false;
};

}  // namespace pm
