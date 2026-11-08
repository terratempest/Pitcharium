#include "Signals.h"

#include <algorithm>
#include <cmath>
#include <random>

namespace testsig {

namespace {
constexpr double kTwoPi = 6.283185307179586;
size_t sampleCount(double seconds) { return static_cast<size_t>(seconds * kRate); }
}  // namespace

double midiToHz(double midi, double a4) { return a4 * std::pow(2.0, (midi - 69.0) / 12.0); }

std::vector<float> sine(double hz, double seconds, double amplitude) {
    std::vector<float> out(sampleCount(seconds));
    for (size_t i = 0; i < out.size(); ++i) {
        out[i] = static_cast<float>(amplitude * std::sin(kTwoPi * hz * i / kRate));
    }
    return out;
}

std::vector<float> harmonicTone(double hz, double seconds, int harmonics, double amplitude,
                                bool skipFundamental) {
    std::vector<double> acc(sampleCount(seconds), 0.0);
    for (int h = skipFundamental ? 2 : 1; h <= harmonics; ++h) {
        if (hz * h >= kRate / 2.0) break;
        for (size_t i = 0; i < acc.size(); ++i) {
            acc[i] += std::sin(kTwoPi * hz * h * i / kRate) / h;
        }
    }
    double peak = 1e-12;
    for (double v : acc) peak = std::max(peak, std::fabs(v));
    std::vector<float> out(acc.size());
    for (size_t i = 0; i < acc.size(); ++i) out[i] = static_cast<float>(acc[i] / peak * amplitude);
    return out;
}

std::vector<float> chord(const std::vector<double>& hz, double seconds, double amplitude) {
    std::vector<double> acc(sampleCount(seconds), 0.0);
    for (double f : hz) {
        for (size_t i = 0; i < acc.size(); ++i) acc[i] += std::sin(kTwoPi * f * i / kRate);
    }
    double peak = 1e-12;
    for (double v : acc) peak = std::max(peak, std::fabs(v));
    std::vector<float> out(acc.size());
    for (size_t i = 0; i < acc.size(); ++i) out[i] = static_cast<float>(acc[i] / peak * amplitude);
    return out;
}

std::vector<float> silence(double seconds) { return std::vector<float>(sampleCount(seconds), 0.0f); }

std::vector<float> noise(double seconds, double amplitude, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
    std::vector<float> out(sampleCount(seconds));
    for (float& v : out) v = static_cast<float>(dist(rng) * amplitude);
    return out;
}

std::vector<float> mix(const std::vector<float>& a, const std::vector<float>& b) {
    std::vector<float> out(std::max(a.size(), b.size()), 0.0f);
    for (size_t i = 0; i < a.size(); ++i) out[i] += a[i];
    for (size_t i = 0; i < b.size(); ++i) out[i] += b[i];
    return out;
}

}  // namespace testsig
