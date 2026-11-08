#include "CaptureFramer.h"

#include <algorithm>
#include <cstring>

namespace pm {

CaptureFramer::CaptureFramer(const AnalysisMetrics& metrics)
    : metrics_(metrics),
      pending_(static_cast<size_t>(metrics.windowSamples) * 4 + 8192, 0.0f),
      frame_(static_cast<size_t>(metrics.windowSamples), 0.0f) {
    // orig 0xDC858: the pending ring starts with W-H zeros, so the first frame
    // is emitted after one hop of real audio.
    pendingEnd_ = metrics_.windowSamples - metrics_.hopSamples;
}

void CaptureFramer::process(const float* samples, int count, FrameSink& sink) {
    const int step = metrics_.decimation;
    for (int i = 0; i < count; ++i) {
        // orig 0xD59A0: the capture gain adapter halves every sample (arithmetic >> 1).
        // orig 0xDA918: decimation keeps every step-th sample, no anti-alias filter,
        // with the phase carried across callbacks.
        if (decimationPhase_ == 0) {
            if (pendingEnd_ == static_cast<int>(pending_.size())) {
                // Compact: move the live region to the start of the buffer.
                const int live = pendingEnd_ - pendingHead_;
                std::memmove(pending_.data(), pending_.data() + pendingHead_,
                             static_cast<size_t>(live) * sizeof(float));
                pendingHead_ = 0;
                pendingEnd_ = live;
            }
            pending_[static_cast<size_t>(pendingEnd_++)] = samples[i] * 0.5f;
        }
        decimationPhase_ = (decimationPhase_ + 1) % step;
        if (pendingEnd_ - pendingHead_ >= metrics_.windowSamples) emitReadyFrames(sink);
    }
}

void CaptureFramer::emitReadyFrames(FrameSink& sink) {
    const int window = metrics_.windowSamples;
    const int half = window / 2;
    while (pendingEnd_ - pendingHead_ >= window) {
        // orig 0xDA918: swap the two halves (fftshift) so the window centre sits at index 0.
        const float* source = pending_.data() + pendingHead_;
        std::memcpy(frame_.data(), source + half, static_cast<size_t>(half) * sizeof(float));
        std::memcpy(frame_.data() + half, source, static_cast<size_t>(half) * sizeof(float));

        // Frame time: the original stamps hop*1000/rate milliseconds per frame.
        const double frameTimeMs = static_cast<double>(framesEmitted_ + framesDropped_ + 1) *
                                   metrics_.hopSamples * 1000.0 / metrics_.sampleRateHz;
        if (sink.offerFrame(frame_.data(), window, frameTimeMs)) {
            ++framesEmitted_;
        } else {
            ++framesDropped_;  // orig 0xD7828: dropped when the next worker is busy
        }
        pendingHead_ += metrics_.hopSamples;
    }
}

}  // namespace pm
