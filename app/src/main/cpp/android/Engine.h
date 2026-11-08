// Owns the whole native app: mic -> framer -> worker pool -> tracker/spectrogram -> Vulkan.
//
// Threads:
//   UI thread      control calls from JNI (surface, settings, capture on/off)
//   audio thread   onMicSamples(): framing and frame hand-off only
//   4 workers      FrameAnalyzer (inside WorkerPool)
//   render thread  collects results, updates the tracker and spectrogram, draws
#pragma once

#include <android/native_window.h>

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "AnalysisSettings.h"
#include "CaptureFramer.h"
#include "Geometry.h"
#include "MicInput.h"
#include "NoteTracker.h"
#include "RadialScene.h"
#include "SpectrogramHistory.h"
#include "VulkanRenderer.h"
#include "WorkerPool.h"

namespace pm {

enum class ViewMode { Spectrogram = 0, Radial = 1, None = 2 };

// What the Compose screens read at display rate.
struct EngineReadout {
    bool hasNote = false;
    int midiNote = -1;
    float cents = 0.0f;
    float frequencyHz = 0.0f;
    float signalDb = -120.0f;  // 10*log10 of the analysis frame energy
    float renderFps = 0.0f;    // last 5 s window
    float renderMs = 0.0f;     // render-thread CPU per frame

    bool operator==(const EngineReadout&) const = default;
};

class Engine final : public MicConsumer {
public:
    Engine();
    ~Engine() override;

    void setSurface(ANativeWindow* window);  // nullptr when the surface is destroyed
    void onSurfaceResized();
    // Which view the surface shows; analysis continues in every mode. `density` is pixels per dp.
    void setViewMode(ViewMode mode, float density);
    void setSettings(const AnalysisSettings& settings);
    void setCaptureActive(bool active);
    // Debug builds only: mixes a sine of this frequency into the mic signal (0 = off).
    void setTestToneHz(float hz) { testToneHz_.store(hz); }

    void onMicSamples(const float* samples, int count) override;

    // Blocks until the readout changes or `timeoutMs` passes. Returns false if there is nothing
    // new. One waiter at a time.
    bool waitForReadout(EngineReadout& out, int timeoutMs);
    void cancelReadoutWait();

private:
    void rebuildAnalysisLocked();
    void startRenderThread();
    void stopRenderThread();
    void renderLoop();
    void wake();
    void buildScene(ViewMode mode, bool inTune, int width, int height, GeometryBatch& batch,
                    SpectrogramPlacement& placement);

    // Analysis state. The audio thread touches framer_/pool_ only while the mic runs;
    // they are replaced only with the mic stopped.
    std::mutex analysisMutex_;
    AnalysisSettings settings_;
    std::unique_ptr<CaptureFramer> framer_;
    std::unique_ptr<WorkerPool> pool_;
    std::unique_ptr<NoteTracker> tracker_;
    SpectrogramHistory history_;  // render thread only

    MicInput mic_;
    std::atomic<float> testToneHz_{0.0f};
    std::atomic<ViewMode> viewMode_{ViewMode::Spectrogram};
    std::atomic<float> density_{1.0f};
    double testTonePhase_ = 0.0;  // audio thread only
    std::vector<float> toneBuffer_ = std::vector<float>(8192);  // audio thread only
    std::mutex controlMutex_;  // serializes UI-thread control calls
    bool captureWanted_ = false;

    // Render thread
    std::thread renderThread_;
    std::mutex wakeMutex_;
    std::condition_variable wakeCv_;
    bool wakePending_ = false;
    bool renderRunning_ = false;
    bool resizePending_ = false;
    ANativeWindow* window_ = nullptr;
    GeometryBatch scratchBatch_;
    RadialScene radial_;                                // render thread only
    std::array<float, kPitchClassBins> latestColumn_{};  // render thread only

    // Written by the render thread, read by the UI. Held only for a copy, never while drawing.
    mutable std::mutex readoutMutex_;
    EngineReadout readout_;
    std::condition_variable readoutChanged_;
    uint64_t readoutSequence_ = 0;
    uint64_t readoutSeen_ = 0;
    bool readoutCancelled_ = false;
};

}  // namespace pm
