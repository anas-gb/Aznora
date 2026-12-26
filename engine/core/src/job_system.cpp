#include "aznora/core/job_system.hpp"

#include <algorithm>
#include <exception>

namespace aznora::core {

JobSystem::JobSystem(std::size_t worker_count) {
    if (worker_count == 0) {
        const unsigned hw = std::thread::hardware_concurrency();
        worker_count = hw > 1 ? static_cast<std::size_t>(hw - 1) : 1;
    }
    workers_.reserve(worker_count);
    for (std::size_t i = 0; i < worker_count; ++i) {
        workers_.emplace_back([this] { worker_loop(); });
    }
}

JobSystem::~JobSystem() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    cv_.notify_all();
    for (auto& w : workers_) {
        if (w.joinable()) {
            w.join();
        }
    }
}

void JobSystem::worker_loop() {
    for (;;) {
        std::function<void()> task;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
            if (stopping_ && queue_.empty()) {
                return;
            }
            task = std::move(queue_.front());
            queue_.pop_front();
        }
        task();
    }
}

void JobSystem::parallel_for(std::size_t count, std::size_t grain, const std::function<void(std::size_t, std::size_t)>& fn) {
    if (count == 0) return;
    grain = std::max<std::size_t>(1, grain);
    if (count <= grain) {
        fn(0, count);
        return;
    }

    const std::size_t chunks = (count + grain - 1) / grain;
    std::atomic<std::size_t> remaining{chunks};
    std::mutex done_mutex;
    std::condition_variable done_cv;
    std::mutex err_mutex;
    std::exception_ptr first_error;

    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (std::size_t c = 0; c < chunks; ++c) {
            const std::size_t begin = c * grain;
            const std::size_t end = std::min(count, begin + grain);
            queue_.emplace_back([&, begin, end] {
                try {
                    fn(begin, end);
                } catch (...) {
                    std::lock_guard<std::mutex> elock(err_mutex);
                    if (!first_error) {
                        first_error = std::current_exception();
                    }
                }
                if (remaining.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                    std::lock_guard<std::mutex> dlock(done_mutex);
                    done_cv.notify_one();
                }
            });
        }
    }
    cv_.notify_all();

    std::unique_lock<std::mutex> dlock(done_mutex);
    done_cv.wait(dlock, [&remaining] { return remaining.load(std::memory_order_acquire) == 0; });

    if (first_error) {
        std::rethrow_exception(first_error);
    }
}

}  // namespace aznora::core
