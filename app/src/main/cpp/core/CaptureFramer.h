// Turns the microphone stream into overlapping, half-rotated analysis frames.
// Runs on the audio thread: no allocation after construction.
#pragma once

#include <vector>

#include "AnalysisSettings.h"

namespace pm {

class FrameSink {
public:
    virtual ~FrameSink() = default;
    // Offers one finished frame. Returns false if it was dropped (all consumers busy).
    virtual bool offerFrame(const float* frame, int length, double frameTimeMs) = 0;
};

class CaptureFramer {
public:
    explicit CaptureFramer(const AnalysisMetrics& metrics);

    // `samples` are microphone samples in [-1, 1) at kBaseSampleRate.
    void process(const float* samples, int count, FrameSink& sink);

    long long framesEmitted() const { return framesEmitted_; }
    long long framesDropped() const { return framesDropped_; }

private:
    void emitReadyFrames(FrameSink& sink);

    AnalysisMetrics metrics_;
    std::vector<float> pending_;   // decimated samples waiting to be framed (linear buffer)
    int pendingHead_ = 0;          // index of the oldest unconsumed sample
    int pendingEnd_ = 0;           // one past the newest sample
    int decimationPhase_ = 0;      // carried between callbacks (orig 0xDA918)
    std::vector<float> frame_;     // scratch for the half-rotated frame
    long long framesEmitted_ = 0;
    long long framesDropped_ = 0;
};

}  // namespace pm
