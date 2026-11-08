// User-facing analysis settings and the window/hop they imply.
#pragma once

#include <array>

namespace pm {

enum class WindowType : int { Hann = 0, Gaussian = 1 };
enum class Sensitivity : int { Normal = 0, Maximum = 1 };

// Mirrors the original's audio settings record. Defaults from orig 0x39D84.
struct AnalysisSettings {
    WindowType windowType = WindowType::Gaussian;
    int sampleRateCode = 1;        // 0..2 -> decimation 4, 2, 1
    int analysisRateCode = 2;      // 0..2 -> hop = window/4, /8, /16
    Sensitivity sensitivity = Sensitivity::Normal;  // display only (spectrogram source)
    int calibrationPitchClass = 9; // 0 = C ... 9 = A
    float calibrationHz = 440.0f;
    std::array<float, 12> temperamentCents{};  // per pitch class; all zero = equal temperament

    // True when a change requires rebuilding the analysis pipeline.
    // Sensitivity is excluded, as in the original's cache key (orig 0xDEEAC).
    bool analysisDiffers(const AnalysisSettings& other) const;
};

struct AnalysisMetrics {
    int decimation;      // input samples per analysis sample
    int sampleRateHz;    // analysis sample rate
    int windowSamples;   // W
    int hopSamples;      // H
};

// orig 0x6142C: divisor table {4,2,1} at .so 0x27173C; W = 8192/div; H = W/4, W/8, W/16.
AnalysisMetrics computeMetrics(const AnalysisSettings& settings);

// orig 0xD5630: the A4-equivalent reference frequency implied by the calibration,
// folded by whole octaves to the octave nearest 440 Hz.
double referenceFrequencyHz(const AnalysisSettings& settings);

}  // namespace pm
