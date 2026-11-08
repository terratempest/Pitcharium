// End-to-end detection tests: synthetic WAV-style signals through the full pipeline
// (framer -> analyzer -> tracker), synchronously on the test thread.

#include <algorithm>
#include <chrono>
#include <thread>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "AnalysisSettings.h"
#include "CaptureFramer.h"
#include "FrameAnalyzer.h"
#include "NoteTracker.h"
#include "Signals.h"
#include "TestFramework.h"
#include "WavFile.h"
#include "WorkerPool.h"

using namespace pm;
using namespace testsig;

namespace {

// Runs a signal through the pipeline and keeps the last result and tracker state.
struct Pipeline : FrameSink {
    AnalysisSettings settings;
    AnalysisMetrics metrics;
    std::shared_ptr<const DetectorTables> tables;
    FrameAnalyzer analyzer;
    NoteTracker tracker;
    AnalysisResult last;
    int frames = 0;
    double maxConfidence = 0.0;

    explicit Pipeline(const AnalysisSettings& s)
        : settings(s),
          metrics(computeMetrics(s)),
          tables(std::make_shared<const DetectorTables>(metrics, s)),
          analyzer(tables),
          tracker(tables) {}

    bool offerFrame(const float* frame, int, double timeMs) override {
        analyzer.analyze(frame, last);
        last.frameTimeMs = timeMs;
        tracker.update(last, timeMs);
        tracker.updateDisplay(static_cast<float>(metrics.hopSamples * 1000.0 / metrics.sampleRateHz));
        maxConfidence = std::max(maxConfidence, static_cast<double>(last.confidence));
        ++frames;
        return true;
    }

    void run(const std::vector<float>& signal) {
        CaptureFramer framer(metrics);
        const int block = 512;
        for (size_t i = 0; i < signal.size(); i += block) {
            const int n = static_cast<int>(std::min<size_t>(block, signal.size() - i));
            framer.process(signal.data() + i, n, *this);
        }
    }
};

AnalysisSettings settingsFor(WindowType window, int rateCode, int hopCode = 2) {
    AnalysisSettings s;
    s.windowType = window;
    s.sampleRateCode = rateCode;
    s.analysisRateCode = hopCode;
    return s;
}

double centsOff(const TrackedNote& note) {
    return (note.measuredPitch - note.midiNote) * 100.0;
}

int argmax(const std::vector<float>& v) {
    return static_cast<int>(std::max_element(v.begin(), v.end()) - v.begin());
}

}  // namespace

TEST(PureSinesDetectedAcrossRange) {
    // Notes inside the range each sample-rate setting can resolve (Nyquist 5.5/11/22 kHz).
    const int notes[] = {40, 45, 52, 57, 60, 64, 69, 76, 81, 88, 93};
    for (WindowType window : {WindowType::Gaussian, WindowType::Hann}) {
        for (int rate = 0; rate < 3; ++rate) {
            for (int midi : notes) {
                Pipeline p(settingsFor(window, rate));
                p.run(sine(midiToHz(midi), 1.0));
                const TrackedNote& n = p.tracker.selected();
                if (n.midiNote != midi || std::fabs(centsOff(n)) > 3.0) {
                    std::printf("    window=%d rate=%d midi=%d -> note %d, %.2f cents\n",
                                static_cast<int>(window), rate, midi, n.midiNote, centsOff(n));
                }
                CHECK_EQ(n.midiNote, midi);
                CHECK_NEAR(centsOff(n), 0.0, 3.0);
            }
        }
    }
}

TEST(DetunedSineReadsCents) {
    for (double cents : {-40.0, -17.0, 12.5, 33.0}) {
        Pipeline p(AnalysisSettings{});
        p.run(sine(midiToHz(69 + cents / 100.0), 1.0));
        const TrackedNote& n = p.tracker.selected();
        CHECK_EQ(n.midiNote, 69);
        CHECK_NEAR(centsOff(n), cents, 2.0);
    }
}

TEST(HarmonicToneGivesFundamentalNotOctave) {
    for (int midi : {40, 45, 50, 57, 62}) {
        Pipeline p(AnalysisSettings{});
        p.run(harmonicTone(midiToHz(midi), 1.0, 12));
        CHECK_EQ(p.tracker.selected().midiNote, midi);
    }
}

TEST(SilenceHasNoConfidenceAndNoNote) {
    Pipeline p(AnalysisSettings{});
    p.run(silence(1.0));
    CHECK_NEAR(p.maxConfidence, 0.0, 1e-6);
    CHECK_EQ(p.tracker.selected().midiNote, -1);
}

TEST(ConfidenceGateIsThirtyDecibels) {
    Pipeline loud(AnalysisSettings{});
    loud.run(sine(440.0, 0.5, 0.5));
    Pipeline quiet(AnalysisSettings{});
    quiet.run(sine(440.0, 0.5, 0.0005));  // ~60 dB below
    CHECK(loud.last.confidence > 0.5f);
    CHECK_NEAR(quiet.last.confidence, 0.0, 1e-6);
}

TEST(ChordChromaPeaksOnChordTones) {
    Pipeline p(AnalysisSettings{});
    p.run(chord({midiToHz(60), midiToHz(64), midiToHz(67)}, 1.0));  // C major
    std::vector<std::pair<float, int>> ranked;
    for (int pc = 0; pc < 12; ++pc) ranked.push_back({p.last.chroma[pc], pc});
    std::sort(ranked.rbegin(), ranked.rend());
    std::vector<int> top = {ranked[0].second, ranked[1].second, ranked[2].second};
    std::sort(top.begin(), top.end());
    CHECK_EQ(top[0], 0);
    CHECK_EQ(top[1], 4);
    CHECK_EQ(top[2], 7);
}

TEST(SpectrogramProfilePeaksAtPitchClassRow) {
    // Row 16 + 32*pc is pitch class pc exactly (orig 0xD481C palette mapping).
    for (int midi : {57, 60, 66}) {
        Pipeline p(AnalysisSettings{});
        p.run(sine(midiToHz(midi), 1.0));
        const int expectedRow = 16 + 32 * (midi % 12);
        CHECK_NEAR(argmax(p.last.pitchClassProfile), expectedRow, 1.0);
        // Normal sensitivity is the same profile dimmed by confidence.
        CHECK_NEAR(*std::max_element(p.last.pitchClassProfileDimmed.begin(),
                                     p.last.pitchClassProfileDimmed.end()),
                   p.last.confidence, 0.01);
    }
}

TEST(CalibrationShiftsReference) {
    AnalysisSettings s;
    s.calibrationHz = 442.0f;
    Pipeline p(s);
    p.run(sine(442.0, 1.0));
    CHECK_EQ(p.tracker.selected().midiNote, 69);
    CHECK_NEAR(centsOff(p.tracker.selected()), 0.0, 2.0);
}

TEST(NoisyToneStillDetected) {
    Pipeline p(AnalysisSettings{});
    p.run(mix(sine(midiToHz(57), 1.0, 0.3), noise(1.0, 0.05)));
    CHECK_EQ(p.tracker.selected().midiNote, 57);
}

TEST(WorkerPoolKeepsOrderAndFinishesAll) {
    const AnalysisSettings s;
    const AnalysisMetrics m = computeMetrics(s);
    auto tables = std::make_shared<const DetectorTables>(m, s);
    WorkerPool pool(4, m.windowSamples, [&] { return std::make_unique<FrameAnalyzer>(tables); },
                    nullptr);
    CaptureFramer framer(m);
    std::vector<float> signal = sine(440.0, 2.0);
    std::vector<double> times;
    for (size_t i = 0; i < signal.size(); i += 512) {
        framer.process(signal.data() + i, static_cast<int>(std::min<size_t>(512, signal.size() - i)),
                       pool);
        pool.collectReady([&](const AnalysisResult& r) { times.push_back(r.frameTimeMs); });
    }
    for (int spin = 0; spin < 200; ++spin) {
        pool.collectReady([&](const AnalysisResult& r) { times.push_back(r.frameTimeMs); });
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK(!times.empty());
    CHECK(std::is_sorted(times.begin(), times.end()));
    CHECK_EQ(static_cast<long long>(times.size()), framer.framesEmitted());
}

TEST(AnalysisSpeedPerFrame) {
    // Not a pass/fail gate: reports the cost of one frame at each window size.
    for (int rate = 0; rate < 3; ++rate) {
        AnalysisSettings s = settingsFor(WindowType::Gaussian, rate);
        const AnalysisMetrics m = computeMetrics(s);
        auto tables = std::make_shared<const DetectorTables>(m, s);
        FrameAnalyzer analyzer(tables);
        AnalysisResult result;
        std::vector<float> frame = sine(440.0, 1.0);
        frame.resize(static_cast<size_t>(m.windowSamples));
        const int iterations = 200;
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < iterations; ++i) analyzer.analyze(frame.data(), result);
        const double us = std::chrono::duration<double, std::micro>(
                              std::chrono::steady_clock::now() - start).count() / iterations;
        std::printf("    W=%d: %.1f us per frame (hop budget %.0f us)\n", m.windowSamples, us,
                    m.hopSamples * 1e6 / m.sampleRateHz);
    }
}

TEST(WriteSignalsForOracle) {
    // Saves the standard signals as 44.1 kHz WAVs so the oracle task can replay them.
    writeWav16("test_sine_a4.wav", sine(440.0, 2.0), kRate);
    writeWav16("test_harmonic_a2.wav", harmonicTone(110.0, 2.0, 12), kRate);
    writeWav16("test_chord_cmaj.wav", chord({261.63, 329.63, 392.0}, 2.0), kRate);
    std::vector<float> back;
    int rate = 0;
    CHECK(readWav16("test_sine_a4.wav", back, rate));
    CHECK_EQ(rate, kRate);
    CHECK_EQ(back.size(), static_cast<size_t>(2 * kRate));
}
