// Note tracker (orig 0x109DD8 ctor, 0x106DC0 update, 0x106A10 peak latch, 0x106088 display
// smoothing) plus the pitch readout state of the original needle view (orig 0xBC87C).
// Runs on the render thread, like the original's GL-thread tracker.
#pragma once

#include <array>
#include <memory>
#include <vector>

#include "AnalysisResult.h"
#include "DetectorTables.h"

namespace pm {

// orig NoteRecord (28 bytes). midiNote < 0 means "none".
struct TrackedNote {
    int midiNote = -1;
    float calibratedPitch = -1.0f;  // note + temperament cents / 100
    float measuredPitch = 0.0f;     // continuous MIDI pitch
    float strength = 0.0f;
    float frequencyHz = 0.0f;
    int firstBin = -1;
    int lastBin = -1;
};

// What the readout shows.
struct TrackerDisplay {
    bool hasNote = false;
    int midiNote = -1;
    float cents = 0.0f;        // half-cent steps (orig pitch_steps * 0.5)
    float frequencyHz = 0.0f;  // 0.1 Hz steps
    float opacity = 0.0f;
};

class NoteTracker {
public:
    explicit NoteTracker(std::shared_ptr<const DetectorTables> tables);

    // One analysis result. `nowMs` is a monotonic clock in milliseconds (the original reads
    // the wall clock at this point for its 150 ms latches).
    void update(const AnalysisResult& result, double nowMs);
    // Convenience for the render thread: uses a steady clock.
    void update(const AnalysisResult& result);

    // Display smoothing for `elapsedMs` (orig 0x106088 and the needle view 0xBC87C).
    // Returns true while values are still visibly moving (keep drawing).
    bool updateDisplay(float elapsedMs);

    const TrackedNote& selected() const { return selected_; }  // raw (orig slot 5)
    TrackerDisplay display() const;

    // Smoothed record of the strongest octave of a pitch class (orig slot 8), for labels.
    TrackedNote strongestOfPitchClass(int pitchClass) const;
    // Temperament cents per pitch class (orig slot 3).
    const std::array<float, 12>& centsOffsets() const { return centsOffsets_; }

private:
    struct Latch {  // orig PeakLatch {log, current, pending, changed_at}
        int current = -1;
        int pending = -1;
        double changedAtMs = 0.0;
    };

    template <typename Score>
    static void updateLatch(Latch& latch, const Score& scores, int winner, double nowMs);
    void followPeak(const std::vector<float>& curve, double nowMs);
    float refine(const std::vector<float>& curve, int& index) const;
    void blendRecord(TrackedNote& smoothed, const TrackedNote& raw, float blend) const;

    std::shared_ptr<const DetectorTables> tables_;
    std::array<float, 12> centsOffsets_{};
    std::vector<TrackedNote> notes_;          // orig +0x48
    std::vector<TrackedNote> smoothedNotes_;  // orig +0x54
    TrackedNote selected_;                    // orig +0x60
    TrackedNote smoothedSelected_;            // orig +0x7C
    Latch strongestNote_;                     // orig +0x38
    std::array<Latch, 12> pitchClassOctave_;  // orig +0xA8
    Latch peak_;                              // orig +0xBC
    std::vector<float> strengths_;
    std::array<float, 12> octaveScores_{};
    float confidence_ = 0.0f;

    // Readout (needle view) state.
    TrackedNote shown_;
    int shownPending_ = -1;
    float shownPendingMs_ = 0.0f;
    float visibility_ = 0.0f;
    float opacity_ = 0.0f;
    bool stepsReady_ = false;
    int pitchSteps_ = 0;
    int frequencySteps_ = 0;
};

}  // namespace pm
