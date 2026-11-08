// The per-frame analysis pipeline (orig 0x14FAA8). One instance per worker thread; the
// tables are shared. No allocation in analyze().
#pragma once

#include <memory>
#include <vector>

#include "AnalysisResult.h"
#include "DetectorTables.h"
#include "ReassignedSpectrum.h"

namespace pm {

class FrameAnalyzer {
public:
    explicit FrameAnalyzer(std::shared_ptr<const DetectorTables> tables);

    // `frame`: N half-rotated samples (already halved by the capture stage).
    void analyze(const float* frame, AnalysisResult& out);

    const DetectorTables& tables() const { return *tables_; }

    // Intermediate buffers of the last analyze() call, for stage-by-stage comparison
    // with the original (oracle tests). Names follow the original's frame offsets.
    struct Intermediates {
        const std::vector<float>& power;              // |X|^2 per FFT bin
        const std::vector<float>& frequencyBins;      // reassigned frequency (bins)
        const std::vector<float>& pitchPosition;      // pitch-axis position per FFT bin (-1 = none)
        const std::vector<float>& stage14;            // weighted power
        const std::vector<float>& stage20;            // weighted magnitude
        const std::vector<float>& stage44;            // magnitude on pitch axis
        const std::vector<float>& stage50;            // magnitude above background
        const std::vector<float>& stage5c;            // harmonic minima salience
    };
    Intermediates intermediates() const {
        return {power_,           frequencyBins_,         pitchPosition_,       weightedPower_,
                weightedMagnitude_, magnitudeOnPitchAxis_, magnitudeAboveBackground_,
                harmonicMinimaSalience_};
    }

private:
    void spreadOntoPitchAxis(const std::vector<float>& amplitudes, std::vector<float>& out);
    void positiveHarmonicSum(const std::vector<float>& in, std::vector<float>& out) const;
    void harmonicMinima(const std::vector<float>& in, std::vector<float>& out);
    void subtractSubharmonics(const std::vector<float>& in, float gain,
                              std::vector<float>& out);
    void noteSalience(const std::vector<float>& in, std::vector<float>& out) const;

    std::shared_ptr<const DetectorTables> tables_;
    ReassignedSpectrum spectrum_;

    std::vector<float> normalizedFrame_;
    std::vector<float> power_;
    std::vector<float> frequencyBins_;
    std::vector<float> pitchPosition_;
    std::vector<float> weightedPower_;      // stage14
    std::vector<float> weightedMagnitude_;  // stage20
    std::vector<float> spreadWorkspace_;
    std::vector<float> magnitudeOnPitchAxis_;     // stage44
    std::vector<float> magnitudeAboveBackground_; // stage50
    std::vector<float> harmonicMinimaSalience_;   // stage5c
    std::vector<float> scratch_;
    std::vector<float> harmonicRows_;  // kHarmonicCount x kPitchBins (harmonic minima)
    std::vector<float> laterRow_;      // kPitchBins
    std::vector<float> minimaRow_;     // kPitchBins
};

}  // namespace pm
