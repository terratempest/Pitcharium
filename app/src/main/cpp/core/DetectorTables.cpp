#include "DetectorTables.h"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "pffft.h"

namespace pm {
namespace {

constexpr double kPi = 3.14159265358979323846;

int ceilLog2(int value) {
    int bits = 0;
    while ((1 << bits) < value) ++bits;
    return bits;
}

}  // namespace

DetectorTables::DetectorTables(const AnalysisMetrics& m, const AnalysisSettings& s)
    : metrics(m),
      settings(s),
      referenceHz(referenceFrequencyHz(s)),
      windowSamples(m.windowSamples),
      spectrumBins(m.windowSamples / 2 + 1) {
    const int n = windowSamples;
    fftSetup_ = pffft_new_setup(n, PFFFT_REAL);

    // ---- Gaussian window and its derivative (orig 0x14B6D8) ----
    // g[(i + N/2) & (N-1)] = exp(-x^2), x = (i - N/2) * 3 / (N/2).
    gaussianWindow.assign(static_cast<size_t>(n), 0.0f);
    for (int i = 0; i < n; ++i) {
        const double x = (i - n / 2) * (3.0 / (n / 2));
        gaussianWindow[static_cast<size_t>((i + n / 2) & (n - 1))] =
            static_cast<float>(std::exp(-x * x));
    }
    // dg[m] = (g[m] - g[m-1 mod N]) / (2 pi)  (orig 0x18AB68, constant 0.15915494309189535)
    gaussianDerivativeWindow.assign(static_cast<size_t>(n), 0.0f);
    for (int i = 0; i < n; ++i) {
        const int previous = (i - 1 + n) % n;
        gaussianDerivativeWindow[static_cast<size_t>(i)] = static_cast<float>(
            (static_cast<double>(gaussianWindow[static_cast<size_t>(i)]) -
             gaussianWindow[static_cast<size_t>(previous)]) *
            0.15915494309189535);
    }

    // ---- Hann derivative coefficients (orig 0x14A840) ----
    {
        const double theta = 2.0 * kPi / n;
        const double scale = 1.0 / (8.0 * kPi);
        hannNextCoefficient = {static_cast<float>(scale * (1.0 - std::cos(theta))),
                               static_cast<float>(-scale * std::sin(theta))};
        hannPreviousCoefficient = {static_cast<float>(scale * (1.0 - std::cos(theta))),
                                   static_cast<float>(scale * std::sin(theta))};
    }

    // ---- Bin weights (orig +0x20, +0x2C) ----
    binWeights.assign(static_cast<size_t>(spectrumBins), 0.0f);
    sqrtBinWeights.assign(static_cast<size_t>(spectrumBins), 0.0f);
    const double weightScale = kPi / (n >> 8);
    for (int k = 0; k < spectrumBins; ++k) {
        const double y = weightScale * k;
        const double a = 1.0 - std::exp(-y * y);
        binWeights[static_cast<size_t>(k)] = static_cast<float>(a);
        sqrtBinWeights[static_cast<size_t>(k)] = static_cast<float>(std::sqrt(a));
    }

    // ---- Harmonic offsets and weights (orig +0x50, +0x5C) ----
    // offset_h = (int)(0.5 + P * 65536 * 12 log2(h) / 96) in Q16 pitch bins.
    double harmonicSum = 0.0;
    for (int h = 1; h <= kHarmonicCount; ++h) harmonicSum += 1.0 / h;
    for (int k = 0; k < kHarmonicCount; ++k) {
        const int h = k + 1;
        const double units = 12.0 * std::log2(static_cast<double>(h)) /
                             (kPitchAxisHigh - kPitchAxisLow);
        const long long q16 = static_cast<long long>(0.5 + kPitchBins * 65536.0 * units);
        harmonicOffsetIndex[static_cast<size_t>(k)] = static_cast<int>(q16 >> 16);
        harmonicOffsetFrac[static_cast<size_t>(k)] =
            static_cast<float>(static_cast<double>(q16 & 0xFFFF) / 65536.0);
        harmonicOffsetCeil[static_cast<size_t>(k)] = static_cast<int>((q16 + 0xFFFF) >> 16);
        harmonicWeights[static_cast<size_t>(k)] = static_cast<float>((1.0 / h) / harmonicSum);
    }

    // ---- Forward / backward harmonic counts (orig +0x68, +0x74) ----
    forwardHarmonicCount.assign(kPitchBins, 0);
    backwardHarmonicCount.assign(kPitchBins, 0);
    for (int j = 0; j < kPitchBins; ++j) {
        int forward = 0;
        while (forward < kHarmonicCount &&
               j + harmonicOffsetIndex[static_cast<size_t>(forward)] < kPitchBins - 1) {
            ++forward;
        }
        forwardHarmonicCount[static_cast<size_t>(j)] = forward;
        int backward = 0;
        while (backward < kHarmonicCount &&
               j - harmonicOffsetCeil[static_cast<size_t>(backward)] >= 0) {
            ++backward;
        }
        backwardHarmonicCount[static_cast<size_t>(j)] = backward;
    }

    for (int r = 0; r < kHarmonicCount; ++r) {
        for (int j = r + 1; j < kHarmonicCount; ++j) {
            if (std::gcd(r + 1, j + 1) == 1) coprimeLater[static_cast<size_t>(r)].push_back(j);
        }
    }

    // ---- Compensation curve (orig +0x80) ----
    // b[i] = the bin weight a() evaluated at the fractional FFT bin of pitch bin i.
    // T[j] = sum_k lerp(b, j + offset_k) * c_k ;  comp[j] = min(T) / T[j]  (0 where T = 0).
    {
        std::vector<double> b(kPitchBins);
        for (int i = 0; i < kPitchBins; ++i) {
            const double midi = kPitchAxisLow + static_cast<double>(i) / kBinsPerSemitone;
            const double y = referenceHz * kPi * n / (n >> 8) / metrics.sampleRateHz *
                             std::pow(2.0, (midi - kReferenceNote) / 12.0);
            b[static_cast<size_t>(i)] = 1.0 - std::exp(-y * y);
        }
        std::vector<double> reciprocal(kPitchBins, 0.0);
        double largest = 0.0;
        for (int j = 0; j < kPitchBins; ++j) {
            double total = 0.0;
            for (int k = 0; k < forwardHarmonicCount[static_cast<size_t>(j)]; ++k) {
                const int p = j + harmonicOffsetIndex[static_cast<size_t>(k)];
                const double f = harmonicOffsetFrac[static_cast<size_t>(k)];
                const double value = b[static_cast<size_t>(p)] +
                                     f * (b[static_cast<size_t>(p + 1)] - b[static_cast<size_t>(p)]);
                total += value * harmonicWeights[static_cast<size_t>(k)];
            }
            if (total > 0.0) {
                reciprocal[static_cast<size_t>(j)] = 1.0 / total;
                largest = std::max(largest, reciprocal[static_cast<size_t>(j)]);
            }
        }
        compensation.assign(kPitchBins, 0.0f);
        if (largest > 0.0) {
            for (int j = 0; j < kPitchBins; ++j) {
                compensation[static_cast<size_t>(j)] =
                    static_cast<float>(reciprocal[static_cast<size_t>(j)] / largest);
            }
        }
    }

    // ---- Note salience windows (orig +0x8C, +0x98) ----
    for (int j = 0; j < kBinsPerSemitone; ++j) {
        const int distance = std::abs(j - kBinsPerSemitone / 2);
        noteTriangle[static_cast<size_t>(j)] = static_cast<float>(16 - distance) / 256.0f;
        noteEdges[static_cast<size_t>(j)] = static_cast<float>(distance) / 512.0f;
    }

    // ---- Harmonic mapper kernel (orig 0x1575B8: 12-bit phase, 16 taps, scale 2.0) ----
    // weight(l, f) = exp(-((l - f) / sigma)^2), l = -7..8, sigma = 8/pi; rows sum to 1.
    spreadKernel.assign(static_cast<size_t>(kSpreadPhases) * kSpreadTaps, 0.0f);
    const double sigma = 8.0 / kPi;
    for (int phase = 0; phase < kSpreadPhases; ++phase) {
        const double fraction = static_cast<double>(phase) / kSpreadPhases;
        double row[kSpreadTaps];
        double total = 0.0;
        for (int t = 0; t < kSpreadTaps; ++t) {
            const double d = ((t - 7) - fraction) / sigma;
            row[t] = std::exp(-d * d);
            total += row[t];
        }
        for (int t = 0; t < kSpreadTaps; ++t) {
            spreadKernel[static_cast<size_t>(phase) * kSpreadTaps + t] =
                static_cast<float>(row[t] / total);
        }
    }

    (void)ceilLog2;
}

DetectorTables::~DetectorTables() {
    if (fftSetup_) pffft_destroy_setup(fftSetup_);
}

float DetectorTables::pitchPositionOfHz(double hz) const {
    // orig 0x156AD0: position = 32 * (69 + 12 log2(f / ref) - 11.5)
    if (!(hz > 0.0)) return -1.0f;
    const double midi = kReferenceNote + 12.0 * std::log2(hz / referenceHz);
    const double position = (midi - kPitchAxisLow) * kBinsPerSemitone;
    if (position < 0.0 || position >= kPitchBins) return -1.0f;
    return static_cast<float>(position);
}

double DetectorTables::hzOfPitchPosition(double position) const {
    const double midi = kPitchAxisLow + position / kBinsPerSemitone;
    return referenceHz * std::pow(2.0, (midi - kReferenceNote) / 12.0);
}

}  // namespace pm
