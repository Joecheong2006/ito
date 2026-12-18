// test_parallel_for.cpp
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>
#include <ito/ParallelFor.h>
#include <ito/ThreadPool.h>

using namespace ito;

#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::fprintf(stderr, "FAILED: %s (%s:%d)\n", #cond, __FILE__, __LINE__); \
            std::abort();                                                  \
        }                                                                  \
    } while (0)

// Helper: every index in [begin, end) is visited exactly once, and nothing outside it.
static void check_exactly_once(ThreadPool& pool, std::int64_t begin, std::int64_t end, std::int64_t chunk) {
    const std::int64_t lo = std::min<std::int64_t>(begin, end) - 100;   // margin to catch out-of-range calls
    const std::int64_t hi = std::max<std::int64_t>(begin, end) + 100;
    std::vector<std::atomic<int>> hits(static_cast<std::size_t>(hi - lo));   // zero-initialized

    ParallelFor(pool, begin, end, chunk, [&](std::int64_t i) {
        CHECK(i >= lo && i < hi);
        hits[static_cast<std::size_t>(i - lo)].fetch_add(1, std::memory_order_relaxed);
    });

    for (std::int64_t i = lo; i < hi; ++i) {
        int expected = (i >= begin && i < end) ? 1 : 0;
        CHECK(hits[static_cast<std::size_t>(i - lo)] == expected);
    }
}

// 1. Results are correct. Each index writes its own element, so no synchronization is needed in fn.
static void test_fill() {
    ThreadPool pool;
    std::vector<std::int64_t> v(1'000'000, -1);
    ParallelFor(pool, 0, static_cast<std::int64_t>(v.size()), 256,
                [&](std::int64_t i) { v[static_cast<std::size_t>(i)] = 2 * i; });
    for (std::size_t i = 0; i < v.size(); ++i) CHECK(v[i] == 2 * static_cast<std::int64_t>(i));
}

// 2. Exactly once, across chunk sizes, including chunk = 1 (heaviest counter traffic).
static void test_exactly_once() {
    ThreadPool pool;
    for (std::int64_t chunk : {1, 7, 64, 1000, 100'000})
        check_exactly_once(pool, 0, 100'000, chunk);
}

// 3. Edge cases: the bugs from your first draft live here.
static void test_edge_cases() {
    ThreadPool pool(4);
    check_exactly_once(pool, 0, 0, 1);         // empty: must return, not hang
    check_exactly_once(pool, 10, 5, 1);        // begin > end: no calls
    check_exactly_once(pool, 0, 3, 64);        // smaller than one chunk: 0 helpers
    check_exactly_once(pool, 0, 1000, 64);     // not a multiple of chunk (last chunk partial)
    check_exactly_once(pool, 37, 1000, 10);    // doesn't start at 0
    check_exactly_once(pool, -50, 50, 3);      // negative indices
    check_exactly_once(pool, 0, 1, 1);         // single element
}

// 4. A one-worker pool still works (1 helper + the caller).
static void test_single_worker() {
    ThreadPool pool(1);
    check_exactly_once(pool, 0, 10'000, 16);
}

// 5. Lifetime stress: many short loops, so latch, next and f are created and destroyed constantly.
//    Catches "returned before helpers finished" and latch notify bugs. Also run under AddressSanitizer.
static void test_lifetime_stress() {
    ThreadPool pool(4);
    for (int round = 0; round < 10'000; ++round) {
        std::atomic<int> count{0};
        ParallelFor(pool, 0, 64, 4, [&](std::int64_t) { count.fetch_add(1, std::memory_order_relaxed); });
        CHECK(count == 64);                    // also proves every call finished before return
    }
}

// 6. Two threads run ParallelFor on the same pool at the same time.
static void test_concurrent_loops() {
    ThreadPool pool(4);
    std::vector<std::int64_t> a(200'000, 0), b(200'000, 0);
    std::thread t1([&] { ParallelFor(pool, 0, 200'000, 128, [&](std::int64_t i) { a[i] = i; }); });
    std::thread t2([&] { ParallelFor(pool, 0, 200'000, 128, [&](std::int64_t i) { b[i] = -i; }); });
    t1.join();
    t2.join();
    for (std::int64_t i = 0; i < 200'000; ++i) { CHECK(a[i] == i); CHECK(b[i] == -i); }
}

// 7. Uneven work: a few indices are much more expensive (like glass tiles). Must still be correct.
static void test_uneven_work() {
    ThreadPool pool(4);
    std::vector<double> out(10'000, 0.0);
    ParallelFor(pool, 0, 10'000, 8, [&](std::int64_t i) {
        int iters = (i % 1000 == 0) ? 200'000 : 100;   // 10 very expensive indices
        double x = static_cast<double>(i);
        for (int k = 0; k < iters; ++k) x = std::sqrt(x * x + 1.0);
        out[static_cast<std::size_t>(i)] = x;
    });
    for (std::size_t i = 0; i < out.size(); ++i) CHECK(out[i] > static_cast<double>(i));
}

// ---- Optional benchmark: run an optimized build (NOT under a sanitizer) with --bench ----
static double heavy(std::int64_t i) {
    double x = static_cast<double>(i);
    for (int k = 0; k < 400; ++k) x = std::sqrt(x * x + 1.0);
    return x;
}

static void bench() {
    constexpr std::int64_t N = 200'000;
    std::vector<double> out(N);
    using clock = std::chrono::steady_clock;

    auto t0 = clock::now();
    for (std::int64_t i = 0; i < N; ++i) out[i] = heavy(i);
    double serial = std::chrono::duration<double, std::milli>(clock::now() - t0).count();
    std::printf("serial:          %8.2f ms\n", serial);

    ThreadPool pool;
    for (std::int64_t chunk : {1, 64, 1024}) {
        auto t1 = clock::now();
        ParallelFor(pool, 0, N, chunk, [&](std::int64_t i) { out[i] = heavy(i); });
        double par = std::chrono::duration<double, std::milli>(clock::now() - t1).count();
        std::printf("chunk %5lld:     %8.2f ms   speedup %.2fx  (%zu workers + caller)\n",
                    static_cast<long long>(chunk), par, serial / par, pool.size());
    }
}

int main() {
    test_fill();
    test_exactly_once();
    test_edge_cases();
    test_single_worker();
    test_lifetime_stress();
    test_concurrent_loops();
    test_uneven_work();
    bench();
    std::puts("All stage 4 tests passed.");
}
