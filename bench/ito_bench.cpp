#include <benchmark/benchmark.h>
#include <cmath>
#include <future>
#include <thread>
#include <vector>
#include <ito/ThreadPool.h>
#include <ito/ParallelFor.h>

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
    benchmark::DoNotOptimize(out.data());   // the buffer is now visible to an opaque asm block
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
    benchmark::DoNotOptimize(out.data());   // the buffer is now visible to an opaque asm block
    for (auto _ : st) {
        ParallelFor(pool, 0, kN, chunk, [&](std::int64_t i) { out[i] = heavy(i, iters); });
        benchmark::ClobberMemory();
    }
}
BENCHMARK(BM_ChunkSweep)
    ->ArgsProduct({{1, 4, 16, 64, 256, 1024, 4096, 65536}, {2, 400}})
    ->UseRealTime()->Unit(benchmark::kMillisecond);

// Arg 0 = static split: exactly one chunk per participating thread (workers + caller).
// Any other Arg = dynamic scheduling with that chunk size.
static void BM_Uneven(benchmark::State& st) {
    ThreadPool pool;
    const std::int64_t T = std::int64_t(pool.size()) + 1;
    const bool isStatic = (st.range(0) == 0);
    const std::int64_t chunk = isStatic ? (kN + T - 1) / T : st.range(0);
    st.SetLabel(isStatic ? "static, chunk=" + std::to_string(chunk) : "dynamic");

    std::vector<double> out(kN);
    benchmark::DoNotOptimize(out.data());
    for (auto _ : st) {
        ParallelFor(pool, 0, kN, chunk, [&](std::int64_t i) {
            out[i] = heavy(i, i >= kN * 9 / 10 ? 400 : 20);
        });
        benchmark::ClobberMemory();
    }
}
BENCHMARK(BM_Uneven)->Arg(64)->Arg(1024)->Arg(0)->UseRealTime()->Unit(benchmark::kMillisecond);

// ---- Experiment C: thread-count scaling (also answers 7 vs. 8 workers) ----
static void BM_Scaling(benchmark::State& st) {
    ThreadPool pool(std::size_t(st.range(0)));
    std::vector<double> out(kN);
    for (auto _ : st) {
        ParallelFor(pool, 0, kN, 256, [&](std::int64_t i) { out[i] = heavy(i, 100); });
        benchmark::ClobberMemory();
    }
}
BENCHMARK(BM_Scaling)
    ->Apply([](benchmark::Benchmark* b) {
        const int hw = int(std::max(1u, std::thread::hardware_concurrency()));
        for (int n = 1; n <= hw; ++n) b->Arg(n);   // every size up to the thread count
        b->Arg(hw + hw / 2)->Arg(2 * hw);          // plus two oversubscribed points
    })
    ->UseRealTime()->Unit(benchmark::kMillisecond);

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

// The exact ParallelFor work loop and lambda, on ONE thread.
// If this is slow like ParallelFor, the cause is code generation, not threading.
static void BM_SerialLambda(benchmark::State& st) {
    const int iters = int(st.range(0));
    std::vector<double> out(kN);
    benchmark::DoNotOptimize(out.data());   // the buffer is now visible to an opaque asm block
    auto f = [&](std::int64_t i) { out[i] = heavy(i, iters); };
    for (auto _ : st) {
        std::atomic<std::int64_t> next{0};
        constexpr std::int64_t chunk = 1024;
        for (;;) {
            std::int64_t s = next.fetch_add(chunk);
            if (s >= kN) break;
            std::int64_t e = std::min(s + chunk, kN);
            for (std::int64_t i = s; i < e; ++i) f(i);
        }
        benchmark::ClobberMemory();
    }
}
BENCHMARK(BM_SerialLambda)->Arg(2)->Arg(400)->Unit(benchmark::kMillisecond);

// Where does parallel start winning? Serial vs. parallel across work per element.
static void BM_ItersSerial(benchmark::State& st) {
    const int iters = int(st.range(0));
    std::vector<double> out(kN);
    benchmark::DoNotOptimize(out.data());   // the buffer is now visible to an opaque asm block
    for (auto _ : st) {
        for (std::int64_t i = 0; i < kN; ++i) out[i] = heavy(i, iters);
        benchmark::ClobberMemory();
    }
}
static void BM_ItersParallel(benchmark::State& st) {
    const int iters = int(st.range(0));
    ThreadPool pool;
    std::vector<double> out(kN);
    for (auto _ : st) {
        ParallelFor(pool, 0, kN, 1024, [&](std::int64_t i) { out[i] = heavy(i, iters); });
        benchmark::ClobberMemory();
    }
}
BENCHMARK(BM_ItersSerial)  ->Arg(2)->Arg(5)->Arg(10)->Arg(20)->Arg(50)->Arg(100)->Unit(benchmark::kMillisecond);
BENCHMARK(BM_ItersParallel)->Arg(2)->Arg(5)->Arg(10)->Arg(20)->Arg(50)->Arg(100)->UseRealTime()->Unit(benchmark::kMillisecond);

// New per-index ParallelFor (now a wrapper around the range version)
static void BM_ParallelForIndex(benchmark::State& st) {
    const int iters = int(st.range(0));
    ThreadPool pool;
    std::vector<double> out(kN);
    benchmark::DoNotOptimize(out.data());
    for (auto _ : st) {
        ParallelFor(pool, 0, kN, 1024, [&](std::int64_t i) { out[i] = heavy(i, iters); });
        benchmark::ClobberMemory();
    }
}

// Range version: the callback writes its own inner loop
static void BM_ParallelForRange(benchmark::State& st) {
    const int iters = int(st.range(0));
    ThreadPool pool;
    std::vector<double> out(kN);
    benchmark::DoNotOptimize(out.data());
    for (auto _ : st) {
        ParallelForRange(pool, 0, kN, 1024, [&](std::int64_t lo, std::int64_t hi) {
            for (std::int64_t i = lo; i < hi; ++i) out[i] = heavy(i, iters);
        });
        benchmark::ClobberMemory();
    }
}

BENCHMARK(BM_ParallelForIndex)->Arg(2)->Arg(10)->Arg(100)->UseRealTime()->Unit(benchmark::kMillisecond);
BENCHMARK(BM_ParallelForRange)->Arg(2)->Arg(10)->Arg(100)->UseRealTime()->Unit(benchmark::kMillisecond);

#include <thread>
#include <string>
#include <cstdio>

#ifndef ITO_BUILD_TYPE
#define ITO_BUILD_TYPE "Unkown"
#endif

#ifndef ITO_COMPILER
#define ITO_COMPILER "Unkown"
#endif

int main(int argc, char **argv) {
    benchmark::Initialize(&argc, argv);
    if (benchmark::ReportUnrecognizedArguments(argc, argv)) {
        return 1;
    }

    benchmark::AddCustomContext("ito_build_type", ITO_BUILD_TYPE);
    benchmark::AddCustomContext("ito_compiler", ITO_COMPILER);

#ifdef NDEBUG
    benchmark::AddCustomContext("ito_assert", "off");
#else
    benchmark::AddCustomContext("ito_assert", "on");
#endif

#if defined(__OPTIMIZE__)
    benchmark::AddCustomContext("ito_optimized", "yes");
#elif defined(__GUNC__) || defined(__clangd__)
    benchmark::AddCustomContext("ito_optimized", "no");
#endif

    benchmark::AddCustomContext("ito_pool_size",
            std::to_string(ito::ThreadPool().size()));

    if (std::strcmp(ITO_BUILD_TYPE, "Release") != 0) {
        std::fprintf(stderr, "*** WARNING: ito_bench build as %s, not Release ***\n",
                ITO_BUILD_TYPE);
    }

    benchmark::RunSpecifiedBenchmarks();
    benchmark::Shutdown();

    return 0;
}
