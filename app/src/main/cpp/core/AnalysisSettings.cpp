#include "AnalysisSettings.h"

#include <algorithm>
#include <cmath>

#include "PitchConstants.h"

namespace pm {

bool AnalysisSettings::analysisDiffers(const AnalysisSettings& other) const {
    return windowType != other.windowType || sampleRateCode != other.sampleRateCode ||
           analysisRateCode != other.analysisRateCode ||
           calibrationPitchClass != other.calibrationPitchClass ||
           calibrationHz != other.calibrationHz || temperamentCents != other.temperamentCents;
}

AnalysisMetrics computeMetrics(const AnalysisSettings& settings) {
    static constexpr int kDecimationBySampleRateCode[3] = {4, 2, 1};  // orig .so 0x27173C
    static constexpr int kHopDivisorByAnalysisRateCode[3] = {4, 8, 16};

    const int rateCode = std::clamp(settings.sampleRateCode, 0, 2);
    const int hopCode = std::clamp(settings.analysisRateCode, 0, 2);

    AnalysisMetrics metrics{};
    metrics.decimation = kDecimationBySampleRateCode[rateCode];
    metrics.sampleRateHz = kBaseSampleRate / metrics.decimation;
    metrics.windowSamples = 8192 / metrics.decimation;
    metrics.hopSamples = metrics.windowSamples / kHopDivisorByAnalysisRateCode[hopCode];
    return metrics;
}

double referenceFrequencyHz(const AnalysisSettings& settings) {
    // orig 0xD5630: ref = calHz * 2^((9 - pc - cents[pc]/100) / 12), then folded to nearest 440.
    const int pitchClass = ((settings.calibrationPitchClass % 12) + 12) % 12;
    const double cents = settings.temperamentCents[pitchClass];
    double reference = settings.calibrationHz *
                       std::pow(2.0, (9.0 - pitchClass - cents / 100.0) / 12.0);
    if (!(reference > 0.0)) return 440.0;
    reference *= std::pow(2.0, std::round(std::log2(440.0 / reference)));
    return reference;
}

}  // namespace pm
