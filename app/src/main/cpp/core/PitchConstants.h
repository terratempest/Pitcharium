// Fixed constants of the original analysis pipeline.
// Values come from the original's startup config record (orig 0x62F80, D_00669740).
#pragma once

namespace pm {

inline constexpr int kBaseSampleRate = 44100;      // orig config+0x00: capture rate before decimation
inline constexpr int kAnalysisWorkerCount = 4;     // orig config+0x0C
inline constexpr int kFirstNote = 12;              // orig config+0x10: MIDI C0
inline constexpr int kNoteEnd = 108;               // orig config+0x18: one past the last note (B7)
inline constexpr int kNoteCount = kNoteEnd - kFirstNote;          // 96
inline constexpr int kBinsPerSemitone = 32;        // orig config+0x20
inline constexpr int kPitchBins = kNoteCount * kBinsPerSemitone;  // 3072, orig config+0x1C
inline constexpr float kPitchAxisLow = kFirstNote - 0.5f;         // 11.5
inline constexpr float kPitchAxisHigh = kNoteEnd - 0.5f;          // 107.5
inline constexpr int kPitchClassBins = 12 * kBinsPerSemitone;     // 384: one octave of pitch bins
inline constexpr int kOctaveCount = kNoteCount / 12;              // 8
inline constexpr int kReferenceNote = 69;          // orig .so 0x271F00: A4
inline constexpr int kHarmonicCount = 32;          // orig 0x151488
inline constexpr float kConfidenceRangeDb = 30.0f; // orig 0x18B4D4 call site
inline constexpr int kBackgroundWindowBins = kBinsPerSemitone << 3;  // 256 bins = 8 semitones (orig 0x18CB18)
inline constexpr int kSpectrogramColumns = 256;    // orig 0xD481C

}  // namespace pm
