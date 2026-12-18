#include "ito/ThreadPool.h"

using namespace ito;

ThreadPool::ThreadPool(std::size_t n)
    : ended(false), workers(n)
{
    try {
        for (auto &worker : workers) {
            worker = std::thread{&ThreadPool::worker_thread, this};
        }
    }
    catch (...) {
        shutdown();
        throw;
    }
}

ThreadPool::~ThreadPool() {
    shutdown();
}

void ThreadPool::enqueue(std::function<void()> f) {
    {
        std::lock_guard<std::mutex> lk(mtx);

        if (ended) {
            throw std::runtime_error("enqueue on stopped pool");
        }

        tasks.push(std::move(f));
        in_flight += 1;
    }

    cv.notify_one();
}

void ThreadPool::waitIdle() {
    std::unique_lock<std::mutex> lk(mtx);
    idle_cv.wait(lk, [this]() { return in_flight == 0; });
}

void ThreadPool::worker_thread() {
    while (true) {
        std::unique_lock<std::mutex> lk(mtx);

        cv.wait(lk, [this]() { return ended || !tasks.empty(); });

        if (ended && tasks.empty()) {
            return;
        }

        auto task = std::move(tasks.front());
        tasks.pop();

        lk.unlock();

        task();

        bool zero_flight = false;
        lk.lock();
        zero_flight = (--in_flight == 0);
        lk.unlock();

        if (zero_flight) {
            idle_cv.notify_all();
        }
    }
}

void ThreadPool::shutdown() {
    {
        std::lock_guard<std::mutex> lk(mtx);
        ended = true;
    }

    cv.notify_all();
    for (auto &worker : workers) {
        if (worker.joinable()) {
            worker.join();
        }
    }
}
