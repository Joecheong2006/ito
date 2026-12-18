// test_latch.cpp
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>
#include <ito/Latch.h>
#include <ito/ThreadPool.h>

using namespace ito;
using namespace std::chrono_literals;

#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::fprintf(stderr, "FAILED: %s (%s:%d)\n", #cond, __FILE__, __LINE__); \
            std::abort();                                                  \
        }                                                                  \
    } while (0)

// 1. A latch created at 0 is already open.
static void test_zero_count() {
    Latch latch(0);
    auto t0 = std::chrono::steady_clock::now();
    latch.wait();
    CHECK(std::chrono::steady_clock::now() - t0 < 50ms);
}

// 2. Single thread: count down to 0, then wait returns immediately.
static void test_single_thread() {
    Latch latch(3);
    latch.countDown();
    latch.countDown();
    latch.countDown();
    latch.wait();
}

// 3. Work done before countDown() is visible after wait().
//    Each thread writes its own slot, then counts down. The latch's mutex makes the writes visible.
static void test_results_visible_after_wait() {
    constexpr int N = 8;
    std::vector<int> slots(N, 0);          // plain ints: the latch must provide the synchronization
    Latch latch(N);
    std::vector<std::thread> threads;
    for (int i = 0; i < N; ++i)
        threads.emplace_back([&, i] { slots[i] = i + 1; latch.countDown(); });
    latch.wait();
    for (int i = 0; i < N; ++i) CHECK(slots[i] == i + 1);   // ThreadSanitizer flags this if visibility is broken
    for (auto& t : threads) t.join();
}

// 4. wait() really blocks until the LAST countDown.
static void test_blocks_until_last() {
    Latch latch(3);
    std::atomic<bool> released{false};
    latch.countDown();
    latch.countDown();                     // 1 left

    std::thread waiter([&] { latch.wait(); released = true; });
    std::this_thread::sleep_for(50ms);
    CHECK(!released);                      // still blocked

    latch.countDown();                     // reaches 0
    waiter.join();
    CHECK(released);
}

// 5. All waiters wake up (notify_all, not notify_one).
static void test_multiple_waiters() {
    Latch latch(1);
    std::atomic<int> woke{0};
    std::vector<std::thread> waiters;
    for (int i = 0; i < 4; ++i)
        waiters.emplace_back([&] { latch.wait(); woke.fetch_add(1); });
    std::this_thread::sleep_for(20ms);
    CHECK(woke == 0);
    latch.countDown();
    for (auto& w : waiters) w.join();
    CHECK(woke == 4);
}

// 6. Lifetime stress: exactly the ParallelFor pattern.
//    The latch lives on this stack and is destroyed right after wait() returns,
//    while pool workers may have only just finished countDown().
//    If countDown() notified AFTER unlocking, this would be a use-after-free.
//    Run it under ThreadSanitizer AND separately under AddressSanitizer.
static void test_lifetime_stress() {
    ThreadPool pool(4);
    for (int round = 0; round < 10'000; ++round) {
        Latch latch(3);
        for (int i = 0; i < 3; ++i)
            pool.enqueue([&latch] { latch.countDown(); });
        latch.wait();
    }   // the latch is destroyed every iteration, right after wait()
}

/* MANUAL CHECK (aborts on purpose): counting down too many times must trip the assert.
   Run once in a Debug build, confirm it aborts, then comment it out again.
static void demo_over_countdown() {
    Latch latch(1);
    latch.countDown();
    latch.countDown();   // assert(count > 0) fires
}
*/

int main() {
    test_zero_count();
    test_single_thread();
    test_results_visible_after_wait();
    test_blocks_until_last();
    test_multiple_waiters();
    test_lifetime_stress();
    std::puts("All latch tests passed.");
}
