// test_stage2.cpp
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>
#include <ito/ThreadPool.h>

using namespace ito;
using namespace std::chrono_literals;

// assert() is compiled out when NDEBUG is defined (Release builds). This check always runs.
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::fprintf(stderr, "FAILED: %s (%s:%d)\n", #cond, __FILE__, __LINE__); \
            std::abort();                                                  \
        }                                                                  \
    } while (0)

// 1. waitIdle waits for tasks to FINISH, not just leave the queue.
//    To see why: temporarily change waitIdle's predicate to `tasks.empty()`.
//    This test should then fail, because the last tasks are still sleeping when the queue empties.
static void test_waits_for_completion() {
    std::atomic<int> counter{0};       // declared BEFORE the pool, so it outlives the tasks
    ThreadPool pool(4);
    for (int i = 0; i < 100; ++i)
        pool.enqueue([&] { std::this_thread::sleep_for(5ms); counter.fetch_add(1); });
    pool.waitIdle();
    CHECK(counter == 100);             // checked while the pool is still alive
}

// 2. The same pool can be waited on repeatedly.
static void test_reusable() {
    std::atomic<int> counter{0};
    ThreadPool pool(4);
    for (int round = 1; round <= 3; ++round) {
        for (int i = 0; i < 50; ++i)
            pool.enqueue([&] { std::this_thread::sleep_for(1ms); counter.fetch_add(1); });
        pool.waitIdle();
        CHECK(counter == 50 * round);
    }
}

// 3. Waiting on an idle pool returns immediately.
static void test_idle_pool_returns_immediately() {
    ThreadPool pool(4);
    auto t0 = std::chrono::steady_clock::now();
    pool.waitIdle();
    CHECK(std::chrono::steady_clock::now() - t0 < 50ms);
}

// 4. Several threads waiting at once all wake up. This exercises notify_all vs. notify_one.
static void test_multiple_waiters() {
    std::atomic<int> counter{0};
    ThreadPool pool(4);
    for (int i = 0; i < 50; ++i)
        pool.enqueue([&] { std::this_thread::sleep_for(2ms); counter.fetch_add(1); });

    std::atomic<int> woke{0};
    std::vector<std::thread> waiters;
    for (int i = 0; i < 3; ++i)
        waiters.emplace_back([&] { pool.waitIdle(); CHECK(counter == 50); woke.fetch_add(1); });
    for (auto& w : waiters) w.join();
    CHECK(woke == 3);
}

// 5. Many tiny tasks finishing at nearly the same time.
//    This is where ThreadSanitizer would catch an unlocked read or write of in_flight.
static void test_many_tiny_tasks() {
    std::atomic<int> counter{0};
    ThreadPool pool;
    for (int i = 0; i < 100'000; ++i)
        pool.enqueue([&] { counter.fetch_add(1, std::memory_order_relaxed); });
    pool.waitIdle();
    CHECK(counter == 100'000);
}

// 6. Tasks submitted from other threads while someone is waiting.
//    waitIdle only promises "the pool was idle at some moment", so we join the producers first.
static void test_concurrent_producers_then_wait() {
    std::atomic<int> counter{0};
    ThreadPool pool(4);
    std::vector<std::thread> producers;
    for (int t = 0; t < 4; ++t)
        producers.emplace_back([&] {
            for (int i = 0; i < 2'500; ++i) pool.enqueue([&] { counter.fetch_add(1); });
        });
    for (auto& p : producers) p.join();   // all work submitted...
    pool.waitIdle();                     // ...then wait for it to finish
    CHECK(counter == 10'000);
}

int main() {
    test_waits_for_completion();
    test_reusable();
    test_idle_pool_returns_immediately();
    test_multiple_waiters();
    test_many_tiny_tasks();
    test_concurrent_producers_then_wait();
    std::puts("All stage 2 tests passed.");
}
