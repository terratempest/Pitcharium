// Microphone capture through Oboe at the original's 44.1 kHz, mono, float.
// If the device runs at another rate, Oboe's resampler converts (docs deviations D4).
#pragma once

#include <oboe/Oboe.h>

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

namespace pm {

class MicConsumer {
public:
    virtual ~MicConsumer() = default;
    // Called on the real-time audio thread. Must not block or allocate.
    virtual void onMicSamples(const float* samples, int count) = 0;
};

class MicInput : public oboe::AudioStreamDataCallback, public oboe::AudioStreamErrorCallback {
public:
    explicit MicInput(MicConsumer& consumer) : consumer_(consumer) {}
    ~MicInput() override { stop(); }

    // Opens and starts capture. If the system refuses (for example before the activity is in
    // the foreground), keeps retrying in the background until it succeeds or stop() is called.
    void start();
    void stop();  // blocks until the stream is closed; no callbacks after it returns
    bool isRunning() const;

    oboe::DataCallbackResult onAudioReady(oboe::AudioStream* stream, void* audioData,
                                          int32_t numFrames) override;
    void onErrorAfterClose(oboe::AudioStream* stream, oboe::Result error) override;

private:
    bool openAndStartLocked();
    void retryLoop();

    MicConsumer& consumer_;
    mutable std::mutex mutex_;
    std::shared_ptr<oboe::AudioStream> stream_;
    bool wanted_ = false;
    std::thread retryThread_;
    bool retryRunning_ = false;
    std::condition_variable retryCv_;
};

}  // namespace pm
