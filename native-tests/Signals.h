// Synthetic test signals at the capture rate (44.1 kHz), in [-1, 1).
#pragma once

#include <vector>

namespace testsig {

constexpr int kRate = 44100;

double midiToHz(double midi, double a4 = 440.0);

std::vector<float> sine(double hz, double seconds, double amplitude = 0.5);

// Harmonic tone: partial h has amplitude amplitude/h (h = 1..harmonics).
// With skipFundamental the first partial is omitted (missing-fundamental test).
std::vector<float> harmonicTone(double hz, double seconds, int harmonics, double amplitude = 0.5,
                                bool skipFundamental = false);

// Sum of several equal sine tones, scaled to `amplitude` peak.
std::vector<float> chord(const std::vector<double>& hz, double seconds, double amplitude = 0.5);

std::vector<float> silence(double seconds);

// Deterministic white noise.
std::vector<float> noise(double seconds, double amplitude, unsigned seed = 1);

std::vector<float> mix(const std::vector<float>& a, const std::vector<float>& b);

}  // namespace testsig
