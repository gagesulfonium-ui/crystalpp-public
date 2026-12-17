#include "core/AsyncJobs.h"

#include <algorithm>
#include <chrono>
#include <utility>

namespace cx {

// ---------------------------------------------------------------------- TaskPool
TaskPool::~TaskPool() { Stop(); }

int TaskPool::ThreadCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return static_cast<int>(threads_.size());
}

void TaskPool::Start(int threads) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (running_.load()) return;
    int count = threads;
    if (count <= 0) {
        const unsigned hw = std::thread::hardware_concurrency();
        count = static_cast<int>(hw > 0 ? hw : 4) - 1;
        count = std::max(2, std::min(8, count));
    }
    running_.store(true);
    threads_.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) threads_.emplace_back([this] { WorkerLoop(); });
}

void TaskPool::Stop() {
    std::vector<std::thread> toJoin;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        running_.store(false);
        jobs_.clear();
        queued_.store(0);
        toJoin.swap(threads_);
    }
    cvWork_.notify_all();
    for (auto& t : toJoin) {
        if (t.joinable()) t.join();
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        jobs_.clear();
        queued_.store(0);
    }
    cvIdle_.notify_all();
}

void TaskPool::Submit(std::function<void()> job) {
    if (!job) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (running_.load()) {
            jobs_.push_back(std::move(job));
            queued_.fetch_add(1);
            cvWork_.notify_one();
            return;
        }
    }
    job();
}

void TaskPool::WaitIdle() {
    std::unique_lock<std::mutex> lock(mutex_);
    cvIdle_.wait(lock, [this] { return queued_.load() == 0 && active_.load() == 0; });
}

void TaskPool::WorkerLoop() {
    for (;;) {
        std::function<void()> job;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cvWork_.wait(lock, [this] { return !running_.load() || !jobs_.empty(); });
            if (!running_.load()) return;
            if (jobs_.empty()) continue;
            job = std::move(jobs_.front());
            jobs_.pop_front();
            queued_.fetch_sub(1);
            active_.fetch_add(1);
        }
        try {
            if (job) job();
        } catch (...) {
            // Isolate unexpected task exceptions so the worker thread remains healthy.
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const int active = active_.fetch_sub(1) - 1;
            completed_.fetch_add(1);
            if (active == 0 && queued_.load() == 0) cvIdle_.notify_all();
        }
    }
}

// ------------------------------------------------------------------ ScenePipeline
ScenePipeline::~ScenePipeline() { Shutdown(); }

void ScenePipeline::Initialize(int workerThreads) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (initialized_.load()) return;
    pool_.Start(workerThreads);
    initialized_.store(true);
}

void ScenePipeline::Shutdown() {
    Cancel();
    pool_.Stop();
    std::lock_guard<std::mutex> lock(mutex_);
    current_.reset();
    initialized_.store(false);
}

void ScenePipeline::Cancel() {
    std::shared_ptr<Job> job;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        job = current_;
    }
    if (job) job->progress.cancelled.store(true);
}

uint64_t ScenePipeline::Request(std::shared_ptr<const Structure> structure, const SceneParams& params) {
    if (!initialized_.load()) Initialize();
    auto job = std::make_shared<Job>();
    job->structure = std::move(structure);
    job->params = params;
    job->generation = nextGeneration_.fetch_add(1);
    job->progress.Reset();

    std::shared_ptr<Job> previous;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        previous = current_;
        current_ = job;
    }
    if (previous) previous->progress.cancelled.store(true);

    pool_.Submit([job]() {
        const auto start = std::chrono::steady_clock::now();
        SceneModel result;
        bool ok = false;
        std::string error;
        if (!job->structure) {
            error = "no structure";
        } else {
            try {
                ok = BuildScene(*job->structure, job->params, result, &job->progress);
            } catch (const std::exception& e) {
                error = e.what();
            } catch (...) {
                error = "unknown scene build error";
            }
        }
        const auto end = std::chrono::steady_clock::now();
        const double elapsed = std::chrono::duration<double, std::milli>(end - start).count();
        {
            std::lock_guard<std::mutex> lock(job->mutex);
            job->elapsedMs = elapsed;
        }
        if (job->progress.cancelled.load()) return;
        if (!ok) {
            job->failed.store(true);
            {
                std::lock_guard<std::mutex> lock(job->mutex);
                job->error = error.empty() ? "scene build failed" : error;
            }
            job->progress.stage.store(static_cast<int>(SceneBuildStage::Finished));
            job->progress.fraction.store(1.0f);
            job->completed.store(true);
            return;
        }
        {
            std::lock_guard<std::mutex> lock(job->mutex);
            job->result = std::move(result);
        }
        job->progress.stage.store(static_cast<int>(SceneBuildStage::Finished));
        job->progress.fraction.store(1.0f);
        job->completed.store(true);
    });
    return job->generation;
}

bool ScenePipeline::Ready() const {
    std::shared_ptr<Job> job;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        job = current_;
    }
    return job && job->completed.load() && !job->progress.cancelled.load();
}

bool ScenePipeline::Busy() const {
    std::shared_ptr<Job> job;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        job = current_;
    }
    if (!job) return false;
    return !job->completed.load() && !job->progress.cancelled.load();
}

float ScenePipeline::Progress() const {
    std::shared_ptr<Job> job;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        job = current_;
    }
    return job ? job->progress.fraction.load() : 0.0f;
}

int ScenePipeline::Stage() const {
    std::shared_ptr<Job> job;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        job = current_;
    }
    return job ? job->progress.stage.load() : 0;
}

bool ScenePipeline::Take(SceneModel& out) {
    std::shared_ptr<Job> job;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        job = current_;
    }
    if (!job || !job->completed.load() || job->progress.cancelled.load()) return false;
    if (job->taken.exchange(true)) return false;
    if (job->failed.load()) return false;
    {
        std::lock_guard<std::mutex> lock(job->mutex);
        out = std::move(job->result);
    }
    return true;
}

bool ScenePipeline::Failed() const {
    std::shared_ptr<Job> job;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        job = current_;
    }
    return job && job->failed.load();
}

std::string ScenePipeline::Error() const {
    std::shared_ptr<Job> job;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        job = current_;
    }
    if (!job) return {};
    std::lock_guard<std::mutex> lock(job->mutex);
    return job->error;
}

double ScenePipeline::ElapsedMs() const {
    std::shared_ptr<Job> job;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        job = current_;
    }
    if (!job) return 0.0;
    std::lock_guard<std::mutex> lock(job->mutex);
    return job->elapsedMs;
}

uint64_t ScenePipeline::Generation() const {
    std::shared_ptr<Job> job;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        job = current_;
    }
    return job ? job->generation : 0;
}

}  // namespace cx
