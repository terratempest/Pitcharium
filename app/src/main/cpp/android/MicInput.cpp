#include "MicInput.h"

#include <android/log.h>

#include <chrono>

#include "PitchConstants.h"

#define LOG_TAG "PitchariumMic"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace pm {

void MicInput::start() {
    std::unique_lock<std::mutex> lock(mutex_);
    wanted_ = true;
    if (stream_ || openAndStartLocked()) return;
    if (retryRunning_) return;
    if (retryThread_.joinable()) {  // a previous retry loop has finished; reap it
        lock.unlock();
        retryThread_.join();
        lock.lock();
        if (!wanted_ || stream_ || retryRunning_) return;
    }
    retryRunning_ = true;
    retryThread_ = std::thread([this] { retryLoop(); });
}

void MicInput::retryLoop() {
    std::unique_lock<std::mutex> lock(mutex_);
    for (int attempt = 0; attempt < 40 && wanted_ && !stream_; ++attempt) {
        retryCv_.wait_for(lock, std::chrono::milliseconds(250));
        if (wanted_ && !stream_ && openAndStartLocked()) break;
    }
    retryRunning_ = false;
}

bool MicInput::openAndStartLocked() {
    oboe::AudioStreamBuilder builder;
    builder.setDirection(oboe::Direction::Input)
        ->setPerformanceMode(oboe::PerformanceMode::LowLatency)
        ->setSharingMode(oboe::SharingMode::Shared)
        ->setFormat(oboe::AudioFormat::Float)
        ->setChannelCount(oboe::ChannelCount::Mono)
        ->setSampleRate(kBaseSampleRate)  // orig: OpenSL at 44100 Hz
        ->setSampleRateConversionQuality(oboe::SampleRateConversionQuality::High)
        ->setInputPreset(oboe::InputPreset::Generic)  // orig: OpenSL default recording preset
        ->setDataCallback(this)
        ->setErrorCallback(this);

    oboe::Result result = builder.openStream(stream_);
    if (result != oboe::Result::OK) {
        LOGE("openStream failed: %s", oboe::convertToText(result));
        stream_.reset();
        return false;
    }
    result = stream_->requestStart();
    if (result != oboe::Result::OK) {
        LOGE("requestStart failed: %s", oboe::convertToText(result));
        stream_->close();
        stream_.reset();
        return false;
    }
    LOGI("Mic started: %d Hz (device %d Hz), burst %d frames, API %s", stream_->getSampleRate(),
         stream_->getHardwareSampleRate(), stream_->getFramesPerBurst(),
         stream_->getAudioApi() == oboe::AudioApi::AAudio ? "AAudio" : "OpenSLES");
    return true;
}

void MicInput::stop() {
    std::shared_ptr<oboe::AudioStream> stream;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        wanted_ = false;
        stream = std::move(stream_);
    }
    retryCv_.notify_all();
    if (retryThread_.joinable()) retryThread_.join();
    if (stream) {
        stream->stop();
        stream->close();
    }
}

bool MicInput::isRunning() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return stream_ != nullptr;
}

oboe::DataCallbackResult MicInput::onAudioReady(oboe::AudioStream*, void* audioData,
                                                int32_t numFrames) {
    consumer_.onMicSamples(static_cast<const float*>(audioData), numFrames);
    return oboe::DataCallbackResult::Continue;
}

void MicInput::onErrorAfterClose(oboe::AudioStream*, oboe::Result error) {
    // Typically ErrorDisconnected (device change). Reopen if capture is still wanted.
    LOGI("Mic stream closed: %s", oboe::convertToText(error));
    std::lock_guard<std::mutex> lock(mutex_);
    stream_.reset();
    if (wanted_) openAndStartLocked();
}

}  // namespace pm
