// Immutable tables shared by every analysis worker for one settings configuration
// (orig detector constructor 0x151488, window constructors 0x14B6D8 / 0x14A840,
// harmonic mapper 0x1575B8, pitch mapper 0x156AD0).
#pragma once

#include <array>
#include <complex>
#include <memory>
#include <vector>

#include "AnalysisSettings.h"
#include "PitchConstants.h"

struct PFFFT_Setup;

namespace pm {

class DetectorTables {
public:
    DetectorTables(const AnalysisMetrics& metrics, const AnalysisSettings& settings);
    ~DetectorTables();

    DetectorTables(const DetectorTables&) = delete;
    DetectorTables& operator=(const DetectorTables&) = delete;

    const AnalysisMetrics metrics;
    const AnalysisSettings settings;
    const double referenceHz;       // A4-equivalent (orig 0xD5630)
    const int windowSamples;        // N
    const int spectrumBins;         // N/2 + 1

    PFFFT_Setup* fftSetup() const { return fftSetup_; }

    // ---- Window (one of the two is used) ----
    std::vector<float> gaussianWindow;            // g, fftshifted (orig 0x14B6D8)
    std::vector<float> gaussianDerivativeWindow;  // (g[m] - g[m-1]) / 2pi, circular
    std::complex<float> hannNextCoefficient;      // A = s(1 - e^{j theta}), multiplies S[k+1]
    std::complex<float> hannPreviousCoefficient;  // C = s(1 - e^{-j theta}), multiplies S[k-1]

    // ---- Spectral weighting (orig +0x20 / +0x2C) ----
    std::vector<float> binWeights;      // a[k] = 1 - exp(-(pi k / (N >> 8))^2)
    std::vector<float> sqrtBinWeights;  // sqrt(a[k])

    // ---- Harmonics (orig +0x50 / +0x5C / +0x68 / +0x74) ----
    std::array<int, kHarmonicCount> harmonicOffsetIndex{};    // floor(offset)
    std::array<float, kHarmonicCount> harmonicOffsetFrac{};   // offset - floor(offset)
    std::array<int, kHarmonicCount> harmonicOffsetCeil{};     // ceil(offset)
    std::array<float, kHarmonicCount> harmonicWeights{};      // (1/h) / sum(1/h)
    std::vector<int> forwardHarmonicCount;   // per pitch bin, harmonics that fit above
    std::vector<int> backwardHarmonicCount;  // per pitch bin, subharmonics that fit below
    // For each harmonic index r, the later indices j > r with gcd(r+1, j+1) = 1.
    std::array<std::vector<int>, kHarmonicCount> coprimeLater;

    std::vector<float> compensation;  // per pitch bin (orig +0x80)

    // ---- Note salience windows (orig +0x8C / +0x98) ----
    std::array<float, kBinsPerSemitone> noteTriangle{};  // (16 - |j-16|) / 256
    std::array<float, kBinsPerSemitone> noteEdges{};     // |j-16| / 512

    // ---- Harmonic mapper kernel: 4096 phases x 16 taps (orig 0x1575B8) ----
    static constexpr int kSpreadPhases = 4096;
    static constexpr int kSpreadTaps = 16;
    std::vector<float> spreadKernel;

    // Pitch-axis position (in bins) of a frequency, or -1 if outside the axis.
    float pitchPositionOfHz(double hz) const;
    // Frequency at a (fractional) pitch-axis position.
    double hzOfPitchPosition(double position) const;

private:
    PFFFT_Setup* fftSetup_ = nullptr;
};

}  // namespace pm
