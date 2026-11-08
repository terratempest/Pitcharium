// Round-robin analysis workers with drop-if-busy submission and strictly FIFO collection.
// Same protocol as the original pool (orig 0xD7828 push, 0xD904C worker, 0xDA668 pop).
//
// Threads: one producer (the audio thread) calls offerFrame(); one consumer (the render
// thread) calls collectReady(). Neither blocks or allocates.
#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <semaphore>
#include <thread>
#include <vector>

#include "AnalysisResult.h"
#include "CaptureFramer.h"

namespace pm {

class FrameAnalyzer;

class WorkerPool final : public FrameSink {
public:
    using AnalyzerFactory = std::function<std::unique_ptr<FrameAnalyzer>()>;
    using ReadyCallback = std::function<void()>;  // called on a worker thread after each result

    WorkerPool(int workerCount, int windowSamples, const AnalyzerFactory& makeAnalyzer,
               ReadyCallback onResultReady);
    ~WorkerPool() override;

    WorkerPool(const WorkerPool&) = delete;
    WorkerPool& operator=(const WorkerPool&) = delete;

    bool offerFrame(const float* frame, int length, double frameTimeMs) override;

    // Hands every ready result, in submission order, to `consume`. Returns the count.
    int collectReady(const std::function<void(const AnalysisResult&)>& consume);

private:
    enum Status : int { kIdle = 0, kAssigning = 1, kQueued = 2, kReady = 3, kCollecting = 4 };

    struct Worker {
        std::atomic<int> status{kIdle};
        std::counting_semaphore<1 << 16> wake{0};
        std::vector<float> frame;
        double frameTimeMs = 0.0;
        AnalysisResult result;
        std::unique_ptr<FrameAnalyzer> analyzer;
        std::thread thread;
    };

    void run(Worker& worker);

    std::vector<std::unique_ptr<Worker>> workers_;
    std::atomic<bool> stopping_{false};
    int nextInput_ = 0;   // producer-owned
    int nextResult_ = 0;  // consumer-owned
    ReadyCallback onResultReady_;
};

}  // namespace pm
