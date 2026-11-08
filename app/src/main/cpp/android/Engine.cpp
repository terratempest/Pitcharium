#include "Engine.h"

#include <android/log.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <ctime>

#include "FrameAnalyzer.h"
#include "SpectrogramOverlay.h"

#define LOG_TAG "Pitcharium"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGPERF(...) __android_log_print(ANDROID_LOG_INFO, "PitchariumPerf", __VA_ARGS__)

namespace pm {
namespace {

using Clock = std::chrono::steady_clock;

double threadCpuMs() {
    timespec ts{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

}  // namespace

Engine::Engine() : mic_(*this) {
    {
        std::lock_guard<std::mutex> lock(analysisMutex_);
        rebuildAnalysisLocked();
    }
    // Runs for the engine's lifetime: the Radial and Tuner screens have no surface but still
    // need results collected and the tracker updated.
    startRenderThread();
}

Engine::~Engine() {
    mic_.stop();
    stopRenderThread();
    std::lock_guard<std::mutex> lock(analysisMutex_);
    pool_.reset();
}

void Engine::rebuildAnalysisLocked() {
    const AnalysisMetrics metrics = computeMetrics(settings_);
    auto tables = std::make_shared<const DetectorTables>(metrics, settings_);
    pool_.reset();  // joins the old workers first
    pool_ = std::make_unique<WorkerPool>(
        kAnalysisWorkerCount, metrics.windowSamples,
        [tables] { return std::make_unique<FrameAnalyzer>(tables); }, [this] { wake(); });
    framer_ = std::make_unique<CaptureFramer>(metrics);
    tracker_ = std::make_unique<NoteTracker>(tables);
    LOGI("Analysis: %d Hz, window %d, hop %d, %s window", metrics.sampleRateHz,
         metrics.windowSamples, metrics.hopSamples,
         settings_.windowType == WindowType::Gaussian ? "Gaussian" : "Hann");
}

void Engine::setSettings(const AnalysisSettings& settings) {
    std::lock_guard<std::mutex> control(controlMutex_);
    const bool rebuild = settings.analysisDiffers(settings_);
    if (rebuild) mic_.stop();  // no audio callbacks while framer/pool are replaced
    {
        std::lock_guard<std::mutex> lock(analysisMutex_);
        settings_ = settings;
        if (rebuild) rebuildAnalysisLocked();
    }
    if (rebuild && captureWanted_) mic_.start();
    wake();
}

void Engine::setCaptureActive(bool active) {
    std::lock_guard<std::mutex> control(controlMutex_);
    captureWanted_ = active;
    if (active) {
        mic_.start();
    } else {
        mic_.stop();
    }
}

void Engine::onMicSamples(const float* samples, int count) {
    // Audio thread: framer_ and pool_ are stable while the mic runs.
    const float toneHz = testToneHz_.load(std::memory_order_relaxed);
    if (toneHz > 0.0f && count <= static_cast<int>(toneBuffer_.size())) {
        const double step = 2.0 * 3.14159265358979323846 * toneHz / kBaseSampleRate;
        for (int i = 0; i < count; ++i) {
            toneBuffer_[static_cast<size_t>(i)] =
                samples[i] + 0.4f * static_cast<float>(std::sin(testTonePhase_));
            testTonePhase_ = std::fmod(testTonePhase_ + step, 2.0 * 3.14159265358979323846);
        }
        samples = toneBuffer_.data();
    }
    framer_->process(samples, count, *pool_);
}

void Engine::setSurface(ANativeWindow* window) {
    std::lock_guard<std::mutex> control(controlMutex_);
    stopRenderThread();
    if (window_ != nullptr) {
        ANativeWindow_release(window_);
        window_ = nullptr;
    }
    if (window != nullptr) {
        ANativeWindow_acquire(window);
        window_ = window;
    }
    startRenderThread();  // with no window it only collects results
}

bool Engine::waitForReadout(EngineReadout& out, int timeoutMs) {
    std::unique_lock<std::mutex> lock(readoutMutex_);
    readoutChanged_.wait_for(lock, std::chrono::milliseconds(timeoutMs), [this] {
        return readoutCancelled_ || readoutSequence_ != readoutSeen_;
    });
    if (readoutCancelled_) {
        readoutCancelled_ = false;
        return false;
    }
    if (readoutSequence_ == readoutSeen_) return false;
    readoutSeen_ = readoutSequence_;
    out = readout_;
    return true;
}

void Engine::cancelReadoutWait() {
    {
        std::lock_guard<std::mutex> lock(readoutMutex_);
        readoutCancelled_ = true;
    }
    readoutChanged_.notify_all();
}

void Engine::onSurfaceResized() {
    {
        std::lock_guard<std::mutex> lock(wakeMutex_);
        resizePending_ = true;
        wakePending_ = true;
    }
    wakeCv_.notify_one();
}

void Engine::setViewMode(ViewMode mode, float density) {
    density_.store(density);
    viewMode_.store(mode);
    wake();
}

void Engine::wake() {
    {
        std::lock_guard<std::mutex> lock(wakeMutex_);
        wakePending_ = true;
    }
    wakeCv_.notify_one();
}

void Engine::startRenderThread() {
    {
        std::lock_guard<std::mutex> lock(wakeMutex_);
        renderRunning_ = true;
        wakePending_ = true;
    }
    renderThread_ = std::thread([this] { renderLoop(); });
}

void Engine::stopRenderThread() {
    {
        std::lock_guard<std::mutex> lock(wakeMutex_);
        renderRunning_ = false;
    }
    wakeCv_.notify_one();
    if (renderThread_.joinable()) renderThread_.join();
}

void Engine::renderLoop() {
    VulkanRenderer renderer;
    bool animating = false;
    float energy = 0.0f;
    float statsFps = 0.0f;
    float statsMs = 0.0f;
    ViewMode lastMode = ViewMode::None;
    Clock::time_point lastFrame = Clock::now();
    // Render statistics, logged every 5 s (tag PitchariumPerf).
    Clock::time_point statsStart = lastFrame;
    double statsCpuStart = threadCpuMs();
    int statsFrames = 0;
    int statsResults = 0;

    for (;;) {
        bool woken = false;
        {
            std::unique_lock<std::mutex> lock(wakeMutex_);
            if (!animating) {
                wakeCv_.wait_for(lock, std::chrono::milliseconds(500),
                                 [this] { return wakePending_ || !renderRunning_; });
            } else if (window_ == nullptr || viewMode_.load() == ViewMode::None) {
                // No swapchain to pace this loop: limit display smoothing to about 60 Hz.
                wakeCv_.wait_for(lock, std::chrono::milliseconds(16),
                                 [this] { return wakePending_ || !renderRunning_; });
            }
            if (!renderRunning_) break;
            woken = wakePending_;
            wakePending_ = false;
            if (resizePending_) {
                renderer.requestSwapchainRebuild();
                resizePending_ = false;
            }
        }
        if (!woken && !animating) continue;  // nothing changed: draw nothing (battery)

        const ViewMode mode = viewMode_.load();
        if (mode != lastMode) radial_.reset();
        lastMode = mode;
        const bool drawing = window_ != nullptr && mode != ViewMode::None;
        if (drawing && !renderer.isReady() && !renderer.init(window_)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            wake();
            continue;
        }

        const Clock::time_point now = Clock::now();
        const float dtMs =
            std::chrono::duration<float, std::milli>(now - lastFrame).count();
        lastFrame = now;

        {
            std::lock_guard<std::mutex> lock(analysisMutex_);
            const bool maximum = settings_.sensitivity == Sensitivity::Maximum;
            statsResults += pool_->collectReady([&](const AnalysisResult& result) {
                tracker_->update(result);
                // orig 0x7BBE8: Maximum -> unscaled profile, Normal -> confidence-dimmed.
                const float* column = maximum ? result.pitchClassProfile.data()
                                              : result.pitchClassProfileDimmed.data();
                history_.pushColumn(column);
                energy = result.energy;
                std::memcpy(latestColumn_.data(), column, sizeof(float) * latestColumn_.size());
            });
            animating = tracker_->updateDisplay(dtMs);
            if (drawing && mode == ViewMode::Radial &&
                radial_.update(latestColumn_.data(), dtMs * 0.001f)) {
                animating = true;
            }
            const TrackerDisplay display = tracker_->display();
            EngineReadout readout;
            readout.hasNote = display.hasNote;
            readout.midiNote = display.midiNote;
            readout.cents = display.cents;
            readout.frequencyHz = display.frequencyHz;
            readout.signalDb = energy > 1e-12f ? 10.0f * std::log10(energy) : -120.0f;
            readout.renderFps = statsFps;
            readout.renderMs = statsMs;
            bool readoutChanged = false;
            {
                std::lock_guard<std::mutex> readoutLock(readoutMutex_);
                if (!(readout == readout_)) {
                    readout_ = readout;
                    ++readoutSequence_;
                    readoutChanged = true;
                }
            }
            if (readoutChanged) readoutChanged_.notify_all();
            if (drawing) {
                scratchBatch_.clear();
                SpectrogramPlacement placement{};
                const bool inTune = display.hasNote && std::fabs(display.cents) < 5.0f;
                buildScene(mode, inTune, renderer.width(), renderer.height(), scratchBatch_,
                           placement);
                if (!renderer.drawFrame(history_, placement, scratchBatch_)) {
                    renderer.shutdown();  // surface lost; re-init next pass
                    wake();
                }
            }
        }
        ++statsFrames;
        const double statsSeconds = std::chrono::duration<double>(Clock::now() - statsStart).count();
        if (statsSeconds >= 5.0) {
            const double cpuMs = threadCpuMs() - statsCpuStart;
            statsFps = drawing ? static_cast<float>(statsFrames / statsSeconds) : 0.0f;
            statsMs = drawing ? static_cast<float>(cpuMs / std::max(1, statsFrames)) : 0.0f;
            LOGPERF("render: %.1f fps, %.1f results/s, render-thread CPU %.2f ms/frame (%.1f%%)",
                    statsFrames / statsSeconds, statsResults / statsSeconds,
                    cpuMs / std::max(1, statsFrames), cpuMs / (statsSeconds * 10.0));
            statsStart = Clock::now();
            statsCpuStart = threadCpuMs();
            statsFrames = 0;
            statsResults = 0;
        }
    }
    renderer.shutdown();
}

void Engine::buildScene(ViewMode mode, bool inTune, int width, int height, GeometryBatch& batch,
                        SpectrogramPlacement& placement) {
    if (mode == ViewMode::Radial) {
        placement.visible = false;
        radial_.build(batch, static_cast<float>(width), static_cast<float>(height),
                      density_.load(), inTune);
        return;
    }
    // The note readout is drawn by the Compose panel, so the spectrogram fills the surface.
    placement.x0 = 0;
    placement.y0 = 0;
    placement.x1 = static_cast<float>(width);
    placement.y1 = static_cast<float>(height);
    // orig 0x7B974: rotate when the view's own rect is wider than tall.
    placement.rotated = (placement.x1 - placement.x0) > (placement.y1 - placement.y0);
    addSpectrogramOverlay(batch, placement, *tracker_);
}

}  // namespace pm
