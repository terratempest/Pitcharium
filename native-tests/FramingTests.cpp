// Tests for settings, framing and the worker pool protocol.

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

#include "AnalysisSettings.h"
#include "CaptureFramer.h"
#include "TestFramework.h"

using namespace pm;

TEST(MetricsMatchOriginalTable) {
    // orig 0x6142C: div {4,2,1}, W = 8192/div, H = W/4, W/8, W/16.
    const int expectedWindow[3] = {2048, 4096, 8192};
    const int expectedRate[3] = {11025, 22050, 44100};
    for (int rate = 0; rate < 3; ++rate) {
        for (int hop = 0; hop < 3; ++hop) {
            AnalysisSettings s;
            s.sampleRateCode = rate;
            s.analysisRateCode = hop;
            const AnalysisMetrics m = computeMetrics(s);
            CHECK_EQ(m.windowSamples, expectedWindow[rate]);
            CHECK_EQ(m.sampleRateHz, expectedRate[rate]);
            CHECK_EQ(m.hopSamples, expectedWindow[rate] / (4 << hop));
        }
    }
}

TEST(DefaultSettingsMatchOriginal) {
    AnalysisSettings s;
    const AnalysisMetrics m = computeMetrics(s);
    CHECK(s.windowType == WindowType::Gaussian);
    CHECK_EQ(m.sampleRateHz, 22050);
    CHECK_EQ(m.windowSamples, 4096);
    CHECK_EQ(m.hopSamples, 256);
    CHECK_NEAR(referenceFrequencyHz(s), 440.0, 1e-9);
}

TEST(ReferenceFrequencyFoldsToNearest440) {
    AnalysisSettings s;
    s.calibrationPitchClass = 0;  // C
    s.calibrationHz = 261.6255653f;  // C4 at A = 440
    CHECK_NEAR(referenceFrequencyHz(s), 440.0, 1e-3);
    s.calibrationPitchClass = 9;
    s.calibrationHz = 884.0f;  // A5 at A4 = 442
    CHECK_NEAR(referenceFrequencyHz(s), 442.0, 1e-3);
}

namespace {

struct RecordingSink : FrameSink {
    std::vector<std::vector<float>> frames;
    std::vector<double> times;
    bool accept = true;
    bool offerFrame(const float* frame, int length, double timeMs) override {
        if (!accept) return false;
        frames.emplace_back(frame, frame + length);
        times.push_back(timeMs);
        return true;
    }
};

}  // namespace

TEST(FramerHalvesDecimatesAndSwapsHalves) {
    AnalysisSettings s;  // div 2, W 4096, H 256
    const AnalysisMetrics m = computeMetrics(s);
    CaptureFramer framer(m);
    RecordingSink sink;

    // Input ramp: value = index (scaled) so decimation and halving are visible.
    const int inputCount = 512;
    std::vector<float> input(inputCount);
    for (int i = 0; i < inputCount; ++i) input[i] = static_cast<float>(i) / 1024.0f;
    framer.process(input.data(), inputCount, sink);

    // 512 input samples -> 256 decimated = exactly one hop -> one frame (pending was W-H zeros).
    CHECK_EQ(static_cast<int>(sink.frames.size()), 1);
    if (sink.frames.size() == 1) {
        const auto& f = sink.frames[0];
        // Unrotated window: [W-H zeros][256 new samples]. After the half swap the newest
        // samples sit at the end of the first half.
        const int half = m.windowSamples / 2;
        const float newest = f[half - 1];
        const float expected = static_cast<float>(inputCount - 2) / 1024.0f * 0.5f;
        CHECK_NEAR(newest, expected, 1e-7);
        CHECK_NEAR(f[half - 256], 0.0f, 1e-7);  // first decimated sample = input[0] = 0
        CHECK_NEAR(f[half - 255], 2.0f / 1024.0f * 0.5f, 1e-7);
        CHECK_NEAR(f[half], 0.0f, 1e-7);  // second half = older zeros
    }
}

TEST(FramerEmitsOneFramePerHopAndCountsDrops) {
    AnalysisSettings s;
    s.analysisRateCode = 0;  // H = W/4 = 1024 at div 2
    const AnalysisMetrics m = computeMetrics(s);
    CaptureFramer framer(m);
    RecordingSink sink;
    std::vector<float> block(441, 0.1f);
    for (int i = 0; i < 100; ++i) framer.process(block.data(), static_cast<int>(block.size()), sink);
    // 44100 input samples -> 22050 decimated; frames = floor(22050 / 1024) = 21.
    CHECK_EQ(static_cast<int>(sink.frames.size()), 21);
    sink.accept = false;
    for (int i = 0; i < 10; ++i) framer.process(block.data(), static_cast<int>(block.size()), sink);
    CHECK(framer.framesDropped() > 0);
    CHECK_EQ(static_cast<int>(sink.frames.size()), 21);
}
