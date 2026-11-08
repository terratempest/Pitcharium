#include "WorkerPool.h"

#include <algorithm>

#include "FrameAnalyzer.h"

namespace pm {

WorkerPool::WorkerPool(int workerCount, int windowSamples, const AnalyzerFactory& makeAnalyzer,
                       ReadyCallback onResultReady)
    : onResultReady_(std::move(onResultReady)) {
    workers_.reserve(static_cast<size_t>(workerCount));
    for (int i = 0; i < workerCount; ++i) {
        auto worker = std::make_unique<Worker>();
        worker->frame.assign(static_cast<size_t>(windowSamples), 0.0f);
        worker->analyzer = makeAnalyzer();
        workers_.push_back(std::move(worker));
    }
    for (auto& worker : workers_) {
        Worker* raw = worker.get();
        raw->thread = std::thread([this, raw] { run(*raw); });
    }
}

WorkerPool::~WorkerPool() {
    stopping_.store(true);
    for (auto& worker : workers_) worker->wake.release();
    for (auto& worker : workers_) {
        if (worker->thread.joinable()) worker->thread.join();
    }
}

bool WorkerPool::offerFrame(const float* frame, int length, double frameTimeMs) {
    Worker& worker = *workers_[static_cast<size_t>(nextInput_)];
    int expected = kIdle;
    // orig 0xD7828: if the next worker is not idle the frame is dropped and the
    // round-robin index does not advance.
    if (!worker.status.compare_exchange_strong(expected, kAssigning, std::memory_order_acq_rel)) {
        return false;
    }
    const int count = std::min(length, static_cast<int>(worker.frame.size()));
    std::copy(frame, frame + count, worker.frame.begin());
    worker.frameTimeMs = frameTimeMs;
    worker.status.store(kQueued, std::memory_order_release);
    worker.wake.release();
    nextInput_ = (nextInput_ + 1) % static_cast<int>(workers_.size());
    return true;
}

void WorkerPool::run(Worker& worker) {
    for (;;) {
        worker.wake.acquire();
        if (stopping_.load()) return;
        if (worker.status.load(std::memory_order_acquire) != kQueued) continue;
        worker.analyzer->analyze(worker.frame.data(), worker.result);
        worker.result.frameTimeMs = worker.frameTimeMs;
        worker.status.store(kReady, std::memory_order_release);
        if (onResultReady_) onResultReady_();
    }
}

int WorkerPool::collectReady(const std::function<void(const AnalysisResult&)>& consume) {
    int collected = 0;
    for (;;) {
        Worker& worker = *workers_[static_cast<size_t>(nextResult_)];
        int expected = kReady;
        // orig 0xDA668: stop at the first slot that is not ready, so results stay in order.
        if (!worker.status.compare_exchange_strong(expected, kCollecting,
                                                   std::memory_order_acq_rel)) {
            break;
        }
        consume(worker.result);
        worker.status.store(kIdle, std::memory_order_release);
        nextResult_ = (nextResult_ + 1) % static_cast<int>(workers_.size());
        ++collected;
    }
    return collected;
}

}  // namespace pm
