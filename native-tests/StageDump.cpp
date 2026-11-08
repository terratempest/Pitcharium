// stage_dump: runs PitchMaster's analysis on a WAV file and writes
//   <out>/frames.bin  the exact int16 analysis frames (shared with the oracle), and
//   <out>/ours.bin    every stage buffer of every frame, plus tracker output.
//
// Frames are built the way the original builds them (orig 0xDA918): int16 mic samples,
// arithmetic >> 1, sample-picking decimation, W-H zero prefill, halves swapped.
//
// Usage: stage_dump in.wav outDir [windowType sampleRateCode analysisRateCode calibrationHz]

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "AnalysisSettings.h"
#include "FrameAnalyzer.h"
#include "NoteTracker.h"
#include "WavFile.h"

using namespace pm;

namespace {

class RecordWriter {
public:
    explicit RecordWriter(const std::string& path) : out_(path, std::ios::binary) {}
    bool ok() const { return static_cast<bool>(out_); }

    void beginFrame(uint32_t index) {
        out_.write("FRAM", 4);
        put(index);
    }
    void floats(const char* name, const std::vector<float>& values) {
        floats(name, values.data(), values.size());
    }
    void floats(const char* name, const float* values, size_t count) {
        const uint8_t length = static_cast<uint8_t>(std::strlen(name));
        out_.write(reinterpret_cast<const char*>(&length), 1);
        out_.write(name, length);
        put(static_cast<uint32_t>(count));
        out_.write(reinterpret_cast<const char*>(values), static_cast<std::streamsize>(count * 4));
    }
    void scalar(const char* name, float value) { floats(name, &value, 1); }
    void endFrame() {
        const uint8_t zero = 0;
        out_.write(reinterpret_cast<const char*>(&zero), 1);
    }

private:
    void put(uint32_t v) { out_.write(reinterpret_cast<const char*>(&v), 4); }
    std::ofstream out_;
};

// Original framing on int16 samples.
std::vector<std::vector<int16_t>> buildFrames(const std::vector<float>& wav,
                                              const AnalysisMetrics& m) {
    std::vector<int16_t> pending(static_cast<size_t>(m.windowSamples - m.hopSamples), 0);
    int phase = 0;
    for (float sample : wav) {
        const long rounded = std::lround(sample * 32768.0f);
        const int16_t s16 = static_cast<int16_t>(rounded > 32767 ? 32767 : (rounded < -32768 ? -32768 : rounded));
        if (phase == 0) pending.push_back(static_cast<int16_t>(s16 >> 1));
        phase = (phase + 1) % m.decimation;
    }
    std::vector<std::vector<int16_t>> frames;
    const int w = m.windowSamples;
    const int half = w / 2;
    for (size_t head = 0; head + static_cast<size_t>(w) <= pending.size();
         head += static_cast<size_t>(m.hopSamples)) {
        std::vector<int16_t> frame(static_cast<size_t>(w));
        for (int i = 0; i < half; ++i) {
            frame[static_cast<size_t>(i)] = pending[head + static_cast<size_t>(half + i)];
            frame[static_cast<size_t>(half + i)] = pending[head + static_cast<size_t>(i)];
        }
        // orig 0xD904C: the worker clamps -32768 to -32767.
        for (int16_t& v : frame) {
            if (v == -32768) v = -32767;
        }
        frames.push_back(std::move(frame));
    }
    return frames;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s in.wav outDir [window rate hop calHz]\n", argv[0]);
        return 2;
    }
    AnalysisSettings settings;
    if (argc >= 7) {
        settings.windowType = std::atoi(argv[3]) == 0 ? WindowType::Hann : WindowType::Gaussian;
        settings.sampleRateCode = std::atoi(argv[4]);
        settings.analysisRateCode = std::atoi(argv[5]);
        settings.calibrationHz = static_cast<float>(std::atof(argv[6]));
    }
    std::vector<float> wav;
    int rate = 0;
    if (!testsig::readWav16(argv[1], wav, rate) || rate != kBaseSampleRate) {
        std::fprintf(stderr, "need a 44100 Hz PCM16 WAV\n");
        return 1;
    }
    const std::string outDir = argv[2];
    const AnalysisMetrics metrics = computeMetrics(settings);
    const auto frames = buildFrames(wav, metrics);

    {
        std::ofstream out(outDir + "/frames.bin", std::ios::binary);
        uint32_t header[8] = {0x52464D50u /* "PMFR" */,
                                    static_cast<uint32_t>(metrics.windowSamples),
                                    static_cast<uint32_t>(frames.size()),
                                    static_cast<uint32_t>(settings.windowType),
                                    static_cast<uint32_t>(metrics.sampleRateHz),
                                    static_cast<uint32_t>(metrics.hopSamples),
                                    0, 0};
        const float calibration = settings.calibrationHz;
        std::memcpy(&header[6], &calibration, 4);
        out.write(reinterpret_cast<const char*>(header), sizeof(header));
        for (const auto& f : frames) {
            out.write(reinterpret_cast<const char*>(f.data()),
                      static_cast<std::streamsize>(f.size() * 2));
        }
    }

    auto tables = std::make_shared<const DetectorTables>(metrics, settings);
    FrameAnalyzer analyzer(tables);
    NoteTracker tracker(tables);
    AnalysisResult result;
    RecordWriter writer(outDir + "/ours.bin");
    if (!writer.ok()) return 1;

    std::vector<float> frame(static_cast<size_t>(metrics.windowSamples));
    const double hopMs = metrics.hopSamples * 1000.0 / metrics.sampleRateHz;
    for (size_t index = 0; index < frames.size(); ++index) {
        for (size_t i = 0; i < frame.size(); ++i) frame[i] = frames[index][i] / 32768.0f;
        analyzer.analyze(frame.data(), result);
        const double nowMs = static_cast<double>(index + 1) * hopMs;
        tracker.update(result, nowMs);
        tracker.updateDisplay(static_cast<float>(hopMs));

        writer.beginFrame(static_cast<uint32_t>(index));
        writer.scalar("energy", result.energy);
        writer.scalar("confidence", result.confidence);
        const FrameAnalyzer::Intermediates mid = analyzer.intermediates();
        writer.floats("power", mid.power);
        writer.floats("frequency", mid.frequencyBins);
        writer.floats("pitch_map", mid.pitchPosition);
        writer.floats("stage14", mid.stage14);
        writer.floats("stage20", mid.stage20);
        writer.floats("stage44", mid.stage44);
        writer.floats("stage50", mid.stage50);
        writer.floats("stage5c", mid.stage5c);
        writer.floats("stage2c", result.powerOnPitchAxis);
        writer.floats("stage38", result.harmonicSumOfPower);
        writer.floats("stage68", result.salience);
        writer.floats("stage74", result.salienceMinusSubharmonicsStrong);
        writer.floats("stage80", result.salienceMinusSubharmonics);
        writer.floats("periodicA4", result.pitchClassProfile);
        writer.floats("periodic98", result.pitchClassProfileDimmed);
        writer.floats("notes", result.noteSalience);
        writer.floats("chroma", result.chroma);
        const TrackedNote& n = tracker.selected();
        const float trackerValues[4] = {static_cast<float>(n.midiNote), n.measuredPitch,
                                        n.strength, n.frequencyHz};
        writer.floats("tracker", trackerValues, 4);
        writer.endFrame();
    }
    std::printf("%zu frames (W=%d, hop=%d, %d Hz)\n", frames.size(), metrics.windowSamples,
                metrics.hopSamples, metrics.sampleRateHz);
    return 0;
}
