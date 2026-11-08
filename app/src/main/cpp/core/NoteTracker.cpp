#include "NoteTracker.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace pm {
namespace {

constexpr double kLatchHoldMs = 150.0;   // orig 0x106A10 / update_latch
constexpr float kLatchRatio = 1.5f;
constexpr int kPeakRadius = kBinsPerSemitone / 2;  // orig config+0x20 / 2 = 16
constexpr float kShownHoldMs = 249.0f;    // orig 0xBC87C: note change after > 249 ms

double steadyNowMs() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

int firstArgmax(const float* values, int count) {
    int best = 0;
    for (int i = 1; i < count; ++i) {
        if (values[i] > values[best]) best = i;
    }
    return best;
}

}  // namespace

NoteTracker::NoteTracker(std::shared_ptr<const DetectorTables> tables)
    : tables_(std::move(tables)) {
    // Temperament cents relative to the calibration pitch class (orig 0xD5838).
    const AnalysisSettings& s = tables_->settings;
    const int calibrationClass = ((s.calibrationPitchClass % 12) + 12) % 12;
    for (int pc = 0; pc < 12; ++pc) {
        centsOffsets_[static_cast<size_t>(pc)] =
            s.temperamentCents[static_cast<size_t>(pc)] -
            s.temperamentCents[static_cast<size_t>(calibrationClass)];
    }

    // orig 0x109DD8: one record per note, MIDI 12..107.
    notes_.resize(kNoteCount);
    for (int k = 0; k < kNoteCount; ++k) {
        const int midi = kFirstNote + k;
        const double precise =
            midi + static_cast<double>(centsOffsets_[static_cast<size_t>(midi % 12)] * 0.01f);
        TrackedNote& note = notes_[static_cast<size_t>(k)];
        note.midiNote = midi;
        note.calibratedPitch = static_cast<float>(precise);
        note.measuredPitch = static_cast<float>(precise);
        note.strength = 0.0f;
        note.frequencyHz = static_cast<float>(tables_->referenceHz *
                                              std::pow(2.0, (precise - kReferenceNote) / 12.0));
        note.firstBin = std::max(0, static_cast<int>(std::floor(
                                        (precise - 0.5 - kPitchAxisLow) * kBinsPerSemitone)));
        note.lastBin = std::min(kPitchBins - 1, static_cast<int>(std::ceil(
                                                    (precise + 0.5 - kPitchAxisLow) * kBinsPerSemitone)));
    }
    // Close gaps between neighbouring notes (overlaps are left alone).
    for (int k = 0; k + 1 < kNoteCount; ++k) {
        TrackedNote& a = notes_[static_cast<size_t>(k)];
        TrackedNote& b = notes_[static_cast<size_t>(k + 1)];
        if (a.lastBin < b.firstBin) {
            const int middle = (a.lastBin + b.firstBin + 1) / 2;
            a.lastBin = middle;
            b.firstBin = middle;
        }
    }
    smoothedNotes_ = notes_;
    selected_ = notes_[static_cast<size_t>(kReferenceNote - kFirstNote)];
    smoothedSelected_ = selected_;
    for (Latch& latch : pitchClassOctave_) latch.current = 0;
    strengths_.assign(kNoteCount, 0.0f);
}

template <typename Score>
void NoteTracker::updateLatch(Latch& latch, const Score& scores, int winner, double nowMs) {
    // orig update_latch: a challenger must stay the winner for more than 150 ms and stay at
    // least 1.5x the current value on every frame.
    if (winner == latch.pending) {
        if (nowMs - latch.changedAtMs > kLatchHoldMs) {
            latch.current = latch.pending;
            latch.pending = -1;
        }
    } else if (winner == latch.current) {
        latch.pending = -1;
    } else {
        latch.pending = winner;
        latch.changedAtMs = nowMs;
    }
    if (latch.current >= 0 && latch.pending >= 0 &&
        scores[static_cast<size_t>(latch.current)] * kLatchRatio >
            scores[static_cast<size_t>(latch.pending)]) {
        latch.pending = -1;
    }
}

void NoteTracker::followPeak(const std::vector<float>& curve, double nowMs) {
    // orig 0x106A10: move current and pending to the strongest strict local maximum
    // within +-16 bins; the winner is the first global maximum of the whole curve.
    const int n = static_cast<int>(curve.size());
    auto follow = [&](int& position) {
        if (position < 0) return;
        const int begin = std::max(1, position - kPeakRadius);
        const int end = std::min(n - 1, position + kPeakRadius);
        int found = -1;
        for (int i = begin; i < end; ++i) {
            const float v = curve[static_cast<size_t>(i)];
            if (curve[static_cast<size_t>(i - 1)] < v && curve[static_cast<size_t>(i + 1)] < v &&
                (found < 0 || curve[static_cast<size_t>(found)] < v)) {
                found = i;
            }
        }
        position = found;
    };
    follow(peak_.current);
    follow(peak_.pending);
    const int best = firstArgmax(curve.data(), n);
    updateLatch(peak_, curve, best, nowMs);
}

float NoteTracker::refine(const std::vector<float>& curve, int& index) const {
    // orig refine (0x10652C file): hill-climb to the local maximum, then a parabola through
    // the logs of the three samples around it.
    const int n = static_cast<int>(curve.size());
    for (;;) {
        if (index > 1 && curve[static_cast<size_t>(index - 1)] > curve[static_cast<size_t>(index)]) {
            --index;
        } else if (index < n - 2 &&
                   curve[static_cast<size_t>(index + 1)] > curve[static_cast<size_t>(index)]) {
            ++index;
        } else {
            break;
        }
    }
    float position = static_cast<float>(index);
    if (index < 1 || index > n - 2) return position;
    const float a = curve[static_cast<size_t>(index - 1)];
    const float b = curve[static_cast<size_t>(index)];
    const float c = curve[static_cast<size_t>(index + 1)];
    if (a > 0.0f && b > 0.0f && c > 0.0f && a <= b && b >= c) {
        const float la = std::log(a);
        const float lb = std::log(b);
        const float lc = std::log(c);
        const float denominator = (lc + la) - 2.0f * lb;
        if (std::fabs(denominator) > 1e-4f) {
            position += ((la - lc) * 0.5f) / denominator;
            position = std::clamp(position, 0.0f, static_cast<float>(n));
        }
    }
    return position;
}

void NoteTracker::update(const AnalysisResult& result) { update(result, steadyNowMs()); }

void NoteTracker::update(const AnalysisResult& result, double nowMs) {
    const std::vector<float>& strengthCurve = result.salienceMinusSubharmonicsStrong;  // stage74
    const std::vector<float>& pitchCurve = result.harmonicSumOfPower;                  // stage38
    confidence_ = result.confidence;
    const double referenceHz = tables_->referenceHz;

    // Per-note strength and measured pitch.
    for (int k = 0; k < kNoteCount; ++k) {
        TrackedNote& note = notes_[static_cast<size_t>(k)];
        const int first = note.firstBin;
        const int last = note.lastBin;
        int peak = (first + last) >> 1;
        float largest = strengthCurve[static_cast<size_t>(peak)];
        double sum = 0.0;
        for (int j = first; j < last; ++j) {
            const float v = strengthCurve[static_cast<size_t>(j)];
            sum += v;
            if (v > largest) {
                largest = v;
                peak = j;
            }
        }
        strengths_[static_cast<size_t>(k)] =
            last > first ? static_cast<float>(sum / (last - first)) : 0.0f;
        peak = std::clamp(peak, 1, kPitchBins - 1);
        const float position = refine(pitchCurve, peak);
        const double hz = tables_->hzOfPitchPosition(position);
        note.frequencyHz = static_cast<float>(hz);
        note.measuredPitch = static_cast<float>(kReferenceNote + 12.0 * std::log2(hz / referenceHz));
    }

    // Normalize strengths to peak 1, then divide by confidence (all zero when confidence is 0).
    float largest = 0.0f;
    for (float s : strengths_) largest = std::max(largest, s);
    const float peakScale = largest > 0.0f ? 1.0f / largest : 1.0f;
    const float confidenceScale = confidence_ > 0.0f ? 1.0f / confidence_ : 0.0f;
    for (int k = 0; k < kNoteCount; ++k) {
        float s = strengths_[static_cast<size_t>(k)];
        if (largest > 0.0f) s *= peakScale;
        s *= confidenceScale;
        strengths_[static_cast<size_t>(k)] = s;
        notes_[static_cast<size_t>(k)].strength = s;
    }

    updateLatch(strongestNote_, strengths_, firstArgmax(strengths_.data(), kNoteCount), nowMs);

    // Strongest octave per pitch class.
    for (int pc = 0; pc < 12; ++pc) {
        octaveScores_.fill(0.0f);
        for (int octave = 0; octave < kOctaveCount; ++octave) {
            octaveScores_[static_cast<size_t>(octave)] = strengths_[static_cast<size_t>(pc + 12 * octave)];
        }
        updateLatch(pitchClassOctave_[static_cast<size_t>(pc)], octaveScores_,
                    firstArgmax(octaveScores_.data(), 12), nowMs);
    }

    followPeak(strengthCurve, nowMs);
    if (peak_.current < 0) {
        selected_ = TrackedNote{};
        return;
    }

    int peakIndex = peak_.current;
    const float position = refine(pitchCurve, peakIndex);
    const double hz = tables_->hzOfPitchPosition(position);
    const float measured = static_cast<float>(kReferenceNote + 12.0 * std::log2(hz / referenceHz));

    // Nearest note, with the previous selection's distance halved (stickiness).
    int nearest = 0;
    float nearestDistance = 0.0f;
    for (int k = 0; k < kNoteCount; ++k) {
        const TrackedNote& note = notes_[static_cast<size_t>(k)];
        const float weight = note.midiNote == selected_.midiNote ? 0.5f : 1.0f;
        const float distance = std::fabs(note.calibratedPitch - measured) * weight;
        if (k == 0 || distance < nearestDistance) {
            nearest = k;
            nearestDistance = distance;
        }
    }
    const TrackedNote& chosen = notes_[static_cast<size_t>(nearest)];
    selected_.midiNote = chosen.midiNote;
    selected_.calibratedPitch = chosen.calibratedPitch;
    selected_.measuredPitch = measured;
    selected_.strength = strengthCurve[static_cast<size_t>(peakIndex)];
    selected_.frequencyHz = static_cast<float>(hz);
    selected_.firstBin = chosen.firstBin;
    selected_.lastBin = chosen.lastBin;
}

void NoteTracker::blendRecord(TrackedNote& smoothed, const TrackedNote& raw, float blend) const {
    const TrackedNote old = smoothed;
    smoothed = raw;
    smoothed.measuredPitch = old.measuredPitch + blend * (raw.measuredPitch - old.measuredPitch);
    smoothed.strength = old.strength + blend * (raw.strength - old.strength);
    smoothed.frequencyHz = old.frequencyHz + blend * (raw.frequencyHz - old.frequencyHz);
}

bool NoteTracker::updateDisplay(float elapsedMs) {
    const float seconds = std::max(0.0f, elapsedMs) * 0.001f;

    // orig 0x106088: smoothed per-note records and smoothed selection.
    const float noteBlend = 1.0f - std::pow(0.001f, seconds);
    const float selectedBlend = 1.0f - std::pow(1e-8f, seconds);
    for (int k = 0; k < kNoteCount; ++k) {
        blendRecord(smoothedNotes_[static_cast<size_t>(k)], notes_[static_cast<size_t>(k)], noteBlend);
    }
    if (selected_.midiNote < 0) {
        smoothedSelected_.strength -= smoothedSelected_.strength * selectedBlend;
    } else {
        TrackedNote raw = selected_;
        raw.strength = 1.0f;
        blendRecord(smoothedSelected_, raw, selectedBlend);
    }

    // orig 0xBC87C needle-view readout: hold note changes for 250 ms when the pitch moved
    // less than half a semitone; smooth the pitch with 1 - 0.01^s.
    const TrackedNote& observed = selected_;
    if (shown_.midiNote < 0 && shownPending_ < 0) {
        shown_ = smoothedNotes_[static_cast<size_t>(kReferenceNote - kFirstNote)];
        shownPending_ = kReferenceNote;
    }
    float moving = 0.0f;
    if (observed.midiNote < 0) {
        shownPending_ = -1;
        shownPendingMs_ = 0.0f;
        visibility_ = 0.0f;
    } else {
        visibility_ = 1.0f;
        bool waiting = false;
        bool adopted = false;
        if (shown_.midiNote != observed.midiNote) {
            if (shownPending_ < 0) shownPending_ = observed.midiNote;
            waiting = shownPending_ == observed.midiNote;
        }
        if (waiting) {
            shownPendingMs_ += elapsedMs;
            if (shownPendingMs_ > kShownHoldMs) {
                shown_ = observed;
                shownPending_ = -1;
                shownPendingMs_ = 0.0f;
                adopted = true;
            }
        } else {
            shownPending_ = -1;
            shownPendingMs_ = 0.0f;
        }
        const float delta = adopted ? 0.0f : observed.measuredPitch - shown_.measuredPitch;
        if (!(std::fabs(delta) < 0.5f)) {
            shown_ = observed;
        } else {
            const float blend = 1.0f - std::pow(0.01f, seconds);
            shown_.measuredPitch += blend * delta;
            shown_.frequencyHz += blend * (observed.frequencyHz - shown_.frequencyHz);
            moving = std::fabs(delta * (1.0f - blend));
        }
        if (waiting) moving = std::max(moving, 1.0f);  // keep ticking until the hold resolves
    }
    opacity_ += (1.0f - std::pow(1e-7f, seconds)) * (visibility_ - opacity_);

    // Readout steps with 2/3-step hysteresis: half cents and tenths of a hertz.
    if (shown_.midiNote >= 0) {
        const float pitchValue = (shown_.measuredPitch - shown_.calibratedPitch) * 200.0f;
        const float frequencyValue = shown_.frequencyHz * 10.0f;
        const int pitchRounded = static_cast<int>(std::floor(pitchValue + 0.5f));
        const int frequencyRounded = static_cast<int>(std::floor(frequencyValue + 0.5f));
        if (!stepsReady_) {
            stepsReady_ = true;
            pitchSteps_ = pitchRounded;
            frequencySteps_ = frequencyRounded;
        } else {
            if (!(std::fabs(pitchValue - pitchSteps_) < 2.0f / 3.0f)) pitchSteps_ = pitchRounded;
            if (!(std::fabs(frequencyValue - frequencySteps_) < 2.0f / 3.0f)) {
                frequencySteps_ = frequencyRounded;
            }
        }
    }

    const bool fading = std::fabs(visibility_ - opacity_) > 0.004f;
    return fading || moving > 0.0005f;
}

TrackerDisplay NoteTracker::display() const {
    TrackerDisplay d;
    d.hasNote = shown_.midiNote >= 0 && visibility_ > 0.5f;
    d.midiNote = shown_.midiNote;
    d.cents = pitchSteps_ * 0.5f;
    d.frequencyHz = frequencySteps_ * 0.1f;
    d.opacity = opacity_;
    return d;
}

TrackedNote NoteTracker::strongestOfPitchClass(int pitchClass) const {
    const int pc = ((pitchClass % 12) + 12) % 12;
    const int octave = pitchClassOctave_[static_cast<size_t>(pc)].current;
    if (octave < 0) return TrackedNote{};
    const int index = pc + 12 * octave;
    if (index >= kNoteCount) return TrackedNote{};
    return smoothedNotes_[static_cast<size_t>(index)];
}

}  // namespace pm
