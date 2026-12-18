#pragma once

#include <thread>
#include <condition_variable>
#include <queue>
#include <algorithm>
#include <future>

namespace ito {
    class ThreadPool {
    private:
        void worker_thread();
        void shutdown();

        std::size_t in_flight = 0;
        std::condition_variable idle_cv;

        bool ended;
        std::mutex mtx;
        std::condition_variable cv;
        std::vector<std::thread> workers;
        std::queue<std::function<void()>> tasks;

    public:
        ThreadPool(const ThreadPool &) = delete;
        ThreadPool &operator=(const ThreadPool &) = delete;

        explicit ThreadPool(std::size_t n = std::max(1u, std::thread::hardware_concurrency() - 1));
        ~ThreadPool();

        template <typename F>
        using ret_t = std::invoke_result_t<std::decay_t<F>>;

        template <typename F>
        std::future<ret_t<F>> submit(F &&f) {
            auto task = std::make_shared<std::packaged_task<ret_t<F>()>>(std::forward<F>(f));
            auto fut = task->get_future();
            enqueue([task] { (*task)(); });
            return fut;
        }

        void enqueue(std::function<void()> f);
        void waitIdle();

        std::size_t size() const { return workers.size(); }

    };
}
