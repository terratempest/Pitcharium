// Everything one analysis frame produces (orig AnalysisFrameState, 208 bytes, orig 0x14E548).
// Values the original stores as Q15 (0..32767) are stored here as floats in 0..1.
#pragma once

#include <vector>

#include "PitchConstants.h"

namespace pm {

struct AnalysisResult {
    double frameTimeMs = 0.0;
    float energy = 0.0f;       // orig frame+0xCC
    float confidence = 0.0f;   // orig frame+0xC8, 0..1

    // Pitch-axis curves, kPitchBins each (orig stage offsets in brackets).
    std::vector<float> powerOnPitchAxis;           // [stage2c] tracker input
    std::vector<float> harmonicSumOfPower;         // [stage38] tracker 1 pitch curve
    std::vector<float> salience;                   // [stage68] main salience curve
    std::vector<float> salienceMinusSubharmonicsStrong;  // [stage74] tracker strength curve
    std::vector<float> salienceMinusSubharmonics;  // [stage80]

    // One octave folded, kPitchClassBins each.
    std::vector<float> pitchClassProfile;          // [periodicA4] full scale (Sensitivity: Maximum)
    std::vector<float> pitchClassProfileDimmed;    // [periodic98] x confidence (Sensitivity: Normal)

    std::vector<float> noteSalience;               // [notes] kNoteCount
    std::vector<float> chroma;                     // [chroma] 12

    AnalysisResult()
        : powerOnPitchAxis(kPitchBins), harmonicSumOfPower(kPitchBins), salience(kPitchBins),
          salienceMinusSubharmonicsStrong(kPitchBins), salienceMinusSubharmonics(kPitchBins),
          pitchClassProfile(kPitchClassBins), pitchClassProfileDimmed(kPitchClassBins),
          noteSalience(kNoteCount), chroma(12) {}
};

}  // namespace pm
