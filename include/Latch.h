#pragma once

#include <cstddef>
#include <cassert>
#include <mutex>
#include <condition_variable>

namespace ito {
    class Latch {
    private:
        std::mutex mtx;
        std::size_t count;
        std::condition_variable cv;

    public:
        Latch(const Latch &) = delete;
        Latch &operator=(const Latch &) = delete;

        explicit Latch(std::size_t count)
            : count(count) {}

        void countDown() {
            std::lock_guard<std::mutex> lk(mtx);
            assert(count > 0);

            count -= 1;

            if (count == 0) {
                cv.notify_all();
            }
        }

        void wait() {
            std::unique_lock<std::mutex> lk(mtx);
            cv.wait(lk, [this] { return count == 0; });
        }
    };
}
