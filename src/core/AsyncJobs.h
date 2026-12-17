// crystal++ — worker pool and the asynchronous scene pipeline.
#pragma once

#include "SceneBuilder.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace cx {

// Fixed-size FIFO worker pool shared by the scene builder and auxiliary jobs.
class TaskPool {
public:
    TaskPool() = default;
    ~TaskPool();
    TaskPool(const TaskPool&) = delete;
    TaskPool& operator=(const TaskPool&) = delete;

    // threads <= 0 selects hardware_concurrency()-1 clamped to [2, 8].
    void Start(int threads = 0);
    void Stop();
    bool Running() const { return running_.load(); }
    int ThreadCount() const;
    int ActiveCount() const { return active_.load(); }
    int QueuedCount() const { return queued_.load(); }
    int CompletedCount() const { return completed_.load(); }

    void Submit(std::function<void()> job);
    void WaitIdle();

private:
    void WorkerLoop();

    mutable std::mutex mutex_;
    std::condition_variable cvWork_;
    std::condition_variable cvIdle_;
    std::deque<std::function<void()>> jobs_;
    std::vector<std::thread> threads_;
    std::atomic<bool> running_{false};
    std::atomic<int> active_{0};
    std::atomic<int> queued_{0};
    std::atomic<int> completed_{0};
};

// Owns the latest scene build request. At most one build runs at a time; a new
// request cooperatively cancels the previous one and queues behind it.
class ScenePipeline {
public:
    ScenePipeline() = default;
    ~ScenePipeline();
    ScenePipeline(const ScenePipeline&) = delete;
    ScenePipeline& operator=(const ScenePipeline&) = delete;

    void Initialize(int workerThreads = 0);
    void Shutdown();

    // Copies the structure so the caller may free or edit its own instance.
    uint64_t Request(std::shared_ptr<const Structure> structure, const SceneParams& params);

    bool Ready() const;         // newest request finished
    bool Busy() const;          // newest request is queued or running
    float Progress() const;     // 0..1 for the newest request
    int Stage() const;          // SceneBuildStage
    bool Take(SceneModel& out); // moves the finished scene out; true on success
    bool Failed() const;
    std::string Error() const;
    double ElapsedMs() const;
    uint64_t Generation() const;
    void Cancel();

    TaskPool& Pool() { return pool_; }
    const TaskPool& Pool() const { return pool_; }

private:
    struct Job {
        std::shared_ptr<const Structure> structure;
        SceneParams params;
        SceneModel result;
        BuildProgress progress;
        std::atomic<bool> completed{false};
        std::atomic<bool> failed{false};
        std::atomic<bool> taken{false};
        std::mutex mutex;
        std::string error;
        double elapsedMs = 0.0;
        uint64_t generation = 0;
    };

    TaskPool pool_;
    mutable std::mutex mutex_;
    std::shared_ptr<Job> current_;
    std::atomic<uint64_t> nextGeneration_{1};
    std::atomic<bool> initialized_{false};
};

}  // namespace cx
