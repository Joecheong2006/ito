#include <benchmark/benchmark.h>
#include <cmath>
#include <future>
#include <thread>
#include <vector>
#include <ThreadPool.h>
#include <ParallelFor.h>

using namespace ito;
constexpr std::int64_t kN = 1 << 20;   // about 1M indices

static double heavy(std::int64_t i, int iters) {
    double x = double(i);
    for (int k = 0; k < iters; ++k) x = std::sqrt(x * x + 1.0);
    return x;
}

// ---- Baseline: serial ----
static void BM_Serial(benchmark::State& st) {
    const int iters = int(st.range(0));
    std::vector<double> out(kN);
    for (auto _ : st) {
        for (std::int64_t i = 0; i < kN; ++i) out[i] = heavy(i, iters);
        benchmark::ClobberMemory();
    }
}
BENCHMARK(BM_Serial)->Arg(2)->Arg(400)->Unit(benchmark::kMillisecond);

// ---- Experiment A: chunk-size sweep (overhead vs. balance) ----
// args: {chunk, iters}. iters=2 makes the work tiny, so overhead shows; iters=400 hides it.
static void BM_ChunkSweep(benchmark::State& st) {
    const std::int64_t chunk = st.range(0);
    const int iters = int(st.range(1));
    ThreadPool pool;                                   // outside the timed loop
    std::vector<double> out(kN);
    for (auto _ : st) {
        ParallelFor(pool, 0, kN, [&](std::int64_t i) { out[i] = heavy(i, iters); }, chunk);
        benchmark::ClobberMemory();
    }
}
BENCHMARK(BM_ChunkSweep)
    ->ArgsProduct({{1, 4, 16, 64, 256, 1024, 4096, 65536}, {2, 400}})
    ->UseRealTime()->Unit(benchmark::kMillisecond);

// ---- Experiment B: uneven work (the imbalance side) ----
// The last 10% of indices cost 20x. A chunk of about N/9 is effectively a static split.
static void BM_Uneven(benchmark::State& st) {
    const std::int64_t chunk = st.range(0);
    ThreadPool pool;
    std::vector<double> out(kN);
    for (auto _ : st) {
        ParallelFor(pool, 0, kN, [&](std::int64_t i) {
            out[i] = heavy(i, i >= kN * 9 / 10 ? 400 : 20);
        }, chunk);
        benchmark::ClobberMemory();
    }
}
BENCHMARK(BM_Uneven)
    ->Arg(64)->Arg(1024)->Arg((kN + 8) / 9)            // dynamic vs. static split
    ->UseRealTime()->Unit(benchmark::kMillisecond);

// ---- Experiment C: thread-count scaling (also answers 7 vs. 8 workers) ----
static void BM_Scaling(benchmark::State& st) {
    ThreadPool pool(std::size_t(st.range(0)));
    std::vector<double> out(kN);
    for (auto _ : st) {
        ParallelFor(pool, 0, kN, [&](std::int64_t i) { out[i] = heavy(i, 100); }, 256);
        benchmark::ClobberMemory();
    }
}
BENCHMARK(BM_Scaling)->DenseRange(1, 16, 1)->UseRealTime()->Unit(benchmark::kMillisecond);

// ---- Experiment D: why a pool? 1,000 small jobs, four ways ----
constexpr int kJobs = 1000;
constexpr int kJobIters = 200;                         // a few microseconds per job

static void BM_ThreadPerJob(benchmark::State& st) {
    std::vector<double> out(kJobs);
    for (auto _ : st) {
        std::vector<std::thread> ts;
        ts.reserve(kJobs);
        for (int j = 0; j < kJobs; ++j) ts.emplace_back([&, j] { out[j] = heavy(j, kJobIters); });
        for (auto& t : ts) t.join();
        benchmark::ClobberMemory();
    }
}
static void BM_Async(benchmark::State& st) {
    std::vector<double> out(kJobs);
    for (auto _ : st) {
        std::vector<std::future<void>> fs;
        fs.reserve(kJobs);
        for (int j = 0; j < kJobs; ++j)
            fs.push_back(std::async(std::launch::async, [&, j] { out[j] = heavy(j, kJobIters); }));
        for (auto& f : fs) f.get();
        benchmark::ClobberMemory();
    }
}
static void BM_PoolSubmit(benchmark::State& st) {
    ThreadPool pool;
    std::vector<double> out(kJobs);
    for (auto _ : st) {
        std::vector<std::future<void>> fs;
        fs.reserve(kJobs);
        for (int j = 0; j < kJobs; ++j) fs.push_back(pool.submit([&, j] { out[j] = heavy(j, kJobIters); }));
        for (auto& f : fs) f.get();
        benchmark::ClobberMemory();
    }
}
static void BM_PoolEnqueue(benchmark::State& st) {
    ThreadPool pool;
    std::vector<double> out(kJobs);
    for (auto _ : st) {
        for (int j = 0; j < kJobs; ++j) pool.enqueue([&, j] { out[j] = heavy(j, kJobIters); });
        pool.waitIdle();
        benchmark::ClobberMemory();
    }
}
BENCHMARK(BM_ThreadPerJob)->UseRealTime()->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_Async)       ->UseRealTime()->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_PoolSubmit)  ->UseRealTime()->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_PoolEnqueue) ->UseRealTime()->Unit(benchmark::kMicrosecond);

BENCHMARK_MAIN();
