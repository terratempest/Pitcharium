// Windowed FFT with frequency reassignment (orig 0x156068 with window 0x14CD64 or 0x14AF1C).
// For each FFT bin k it yields the power |X[k]|^2 and the reassigned frequency in bins:
//   freq = k + N * Im(X conj D) / |X|^2,  where D is the derivative-window spectrum.
// Spectra are scaled by 1/N.
#pragma once

#include <memory>
#include <vector>

#include "DetectorTables.h"

namespace pm {

class ReassignedSpectrum {
public:
    explicit ReassignedSpectrum(std::shared_ptr<const DetectorTables> tables);
    ~ReassignedSpectrum();

    ReassignedSpectrum(const ReassignedSpectrum&) = delete;
    ReassignedSpectrum& operator=(const ReassignedSpectrum&) = delete;

    // `frame` holds N half-rotated samples. Fills power[k] and frequencyBins[k], k = 0..N/2.
    // Bins with zero power get frequency 0 (orig threshold argument 0).
    void compute(const float* frame, std::vector<float>& power, std::vector<float>& frequencyBins);

private:
    void computeGaussian(const float* frame);
    void computeHann(const float* frame);

    std::shared_ptr<const DetectorTables> tables_;
    float* input_ = nullptr;      // aligned, N
    float* spectrum_ = nullptr;   // aligned, N (ordered real FFT output)
    float* derivative_ = nullptr; // aligned, N
    float* work_ = nullptr;       // aligned, N
    // Complex spectra unpacked to N/2+1 bins.
    std::vector<float> xRe_, xIm_, dRe_, dIm_;
};

}  // namespace pm
