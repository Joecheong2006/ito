// test_stage3.cpp
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include <ito/ThreadPool.h>

using namespace ito;

// assert() is compiled out when NDEBUG is defined (Release builds). This check always runs.
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::fprintf(stderr, "FAILED: %s (%s:%d)\n", #cond, __FILE__, __LINE__); \
            std::abort();                                                  \
        }                                                                  \
    } while (0)

// 1. A value comes back through the future.
static void test_returns_value() {
    ThreadPool pool(4);
    auto fut = pool.submit([] { return 42; });
    CHECK(fut.get() == 42);
}

// 2. void jobs produce a std::future<void>.
static void test_void_return() {
    ThreadPool pool(4);
    std::atomic<bool> ran{false};
    std::future<void> fut = pool.submit([&] { ran = true; });  // the explicit type checks the return type
    fut.get();
    CHECK(ran);
}

// 3. Exceptions travel to get(), keep their exact type and message, and don't break the pool.
static void test_exception_propagates() {
    ThreadPool pool(4);
    auto fut = pool.submit([]() -> int { throw std::runtime_error("boom"); });

    bool caught = false;
    try {
        (void)fut.get();
    } catch (const std::runtime_error& e) {
        caught = (std::string(e.what()) == "boom");
    }
    CHECK(caught);

    pool.waitIdle();                                  // hangs if in_flight wasn't decremented
    CHECK(pool.submit([] { return 7; }).get() == 7);   // the pool still works afterwards
}

// 4. Many independent results.
static void test_many_results() {
    ThreadPool pool;
    std::vector<std::future<long long>> futs;
    for (long long i = 0; i < 1000; ++i)
        futs.push_back(pool.submit([i] { return i * i; }));

    long long sum = 0;
    for (auto& f : futs) sum += f.get();
    CHECK(sum == 332'833'500LL);                       // sum of i^2 for i = 0..999
}

// 5. Move-only captures work. This only compiles because of the shared_ptr<packaged_task> wrapping.
//    Try the same lambda with pool.enqueue(...): it should fail to compile.
static void test_move_only_capture() {
    ThreadPool pool(4);
    auto fut = pool.submit([p = std::make_unique<int>(7)] { return *p; });
    CHECK(fut.get() == 7);
}

// 6. Passing a NAMED lambda leaves the caller's copy intact (std::forward, not std::move).
//    With std::move inside submit, `job`'s vector would be stolen and job() would return 0.
static void test_lvalue_not_stolen() {
    ThreadPool pool(4);
    auto job = [v = std::vector<int>(1000, 1)] { return v.size(); };
    auto fut = pool.submit(job);
    CHECK(fut.get() == 1000);
    CHECK(job() == 1000);                              // the caller's object is untouched
}

// 7. Several threads submitting and collecting results at the same time.
static void test_concurrent_submitters() {
    ThreadPool pool(4);
    std::atomic<long long> total{0};
    std::vector<std::thread> submitters;
    for (int t = 0; t < 4; ++t)
        submitters.emplace_back([&, t] {
            std::vector<std::future<int>> futs;
            for (int i = 0; i < 250; ++i)
                futs.push_back(pool.submit([t, i] { return t * 1000 + i; }));
            long long local = 0;
            for (auto& f : futs) local += f.get();
            total.fetch_add(local);
        });
    for (auto& s : submitters) s.join();

    long long expected = 0;
    for (int t = 0; t < 4; ++t)
        for (int i = 0; i < 250; ++i) expected += t * 1000 + i;
    CHECK(total == expected);
}

// 8. Futures can be discarded. Abandoned results must not hang shutdown or waitIdle.
static void test_discarded_futures() {
    std::atomic<int> counter{0};
    ThreadPool pool(4);
    for (int i = 0; i < 1000; ++i)
        (void)pool.submit([&] { counter.fetch_add(1); });   // the future is dropped immediately
    pool.waitIdle();
    CHECK(counter == 1000);
}

/* PREVIEW OF STAGE 4: run this ONCE by hand, then comment it back out. It hangs forever.
static void demo_nested_wait_deadlock() {
    ThreadPool pool(1);                                // one worker
    auto outer = pool.submit([&] {
        auto inner = pool.submit([] { return 1; });    // queued behind... us
        return inner.get();                            // the only worker blocks waiting for itself
    });
    outer.get();                                       // never returns
}
*/

int main() {
    test_returns_value();
    test_void_return();
    test_exception_propagates();
    test_many_results();
    test_move_only_capture();
    test_lvalue_not_stolen();
    test_concurrent_submitters();
    test_discarded_futures();
    std::puts("All stage 3 tests passed.");
}
