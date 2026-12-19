# ito (糸)

*ito* is Japanese for "thread". It's a small C++17 concurrency library: a thread pool, a latch, and `ParallelFor` loops for 1D ranges and 2D tiles. I built it to learn concurrency from first principles. It's also the CPU backend for my path tracer.
I wanted to understand concurrency libraries like TBB and OpenMP from the core, not just use them, so I decided to build my own.

## What's in it

| Component | Purpose |
|---|---|
| `ThreadPool` | Fixed set of worker threads that run tasks from a shared queue |
| `Latch` | One-shot countdown barrier (C++17 has no `std::latch`) |
| `ParallelForRange` | Core scheduler: splits `[begin, end)` into chunks handed out dynamically |
| `ParallelFor` | Per-index wrapper over `ParallelForRange` |
| `ParallelFor2D` | Splits an image into tiles and maps them onto a 1D range |

```cpp
#include <ito/ThreadPool.h>
#include <ito/ParallelFor.h>

ito::ThreadPool pool;                       // hardware_concurrency() - 1 workers

// Fire-and-forget, and with a result
pool.enqueue([] { do_work(); });
std::future<int> ans = pool.submit([] { return 42; });
pool.waitIdle();

// Data-parallel loops: the calling thread helps
ito::ParallelFor(pool, 0, n, /*chunk=*/1024, [&](int64_t i) { out[i] = f(i); });
ito::ParallelForRange(pool, 0, n, 1024, [&](int64_t lo, int64_t hi) {
    for (int64_t i = lo; i < hi; ++i) out[i] = f(i);
});
ito::ParallelFor2D(pool, width, height, 16, 16, [&](ito::Tile t) { render(t); });
```

## Design

**Thread pool.** One `std::mutex` + `std::condition_variable` guards a `std::queue<std::function<void()>>`. Workers wait with a predicate (so there are no lost wake-ups), move a task out, **unlock**, then run it. Shutdown sets a flag under the lock, wakes everyone, and joins. Workers drain the queue before exiting, so queued work is never dropped. `enqueue` after shutdown throws.

**`submit`.** Wraps the callable in a `std::packaged_task<R()>` held by a `shared_ptr`, because `std::function` requires copyable callables and `packaged_task` is move-only. The returned `std::future` carries the result *or the exception*.

**`waitIdle`.** An `in_flight` counter is incremented in `enqueue` and decremented after a task finishes. A worker decides "I made it zero" *under the lock*, then notifies *outside* it. Reading the counter after unlocking would be a data race.

**`ParallelForRange`.** Participants claim chunks with `next.fetch_add(chunk)` until the range is exhausted. This is dynamic scheduling: fast threads take more chunks, so uneven work balances itself. The calling thread participates instead of blocking, and only `min(pool.size(), chunks - 1)` helpers are enqueued. A `Latch` counts the helpers down. The latch lives on the caller's stack, so `countDown` notifies **under** the lock. Otherwise the caller could return and destroy the latch while a helper is still inside `notify_all`.

**Pool size.** The default is `hardware_concurrency() - 1`, because the caller of `ParallelFor` is the extra participant. The scaling benchmarks below confirm this on both machines.

### Contracts and limitations
- **No nested `ParallelFor`** from inside a pool task, and no `waitIdle()` from inside a task. Both can deadlock.
- The callback must be safe to run concurrently on *distinct* indices or ranges.
- Exceptions: `submit` propagates them through the future. An exception escaping an `enqueue` task or a `ParallelFor` callback terminates the program.
- One shared queue: fine for coarse work, but it's the bottleneck for many tiny jobs (see benchmarks).

## Testing

Each stage has a test: basic pool, `waitIdle`, `submit` (including move-only captures and lvalue callables), `Latch`, `ParallelFor` (every index exactly once, empty ranges, chunk > n, n not divisible by chunk) and `ParallelFor2D` (every pixel exactly once, edge tiles clipped). All pass under **ThreadSanitizer** on macOS.

```sh
# run ctest
cmake --preset tests && cmake --build --preset tests && ctest --preset tests
```

## Benchmarks

Benchmarks use Google Benchmark. The kernel is a dependent chain of `sqrt` calls per element over 2²⁰ elements, so "iters" controls how much work each element takes.

### Machines
| | MacBook Air | Windows laptop |
|---|---|---|
| CPU | Apple M3 (4P + 4E), 8 threads | Intel i9-14900HX (8P + 16E), 32 threads |
| Compiler | AppleClang 21.0 | MSVC 19.44 |
| Build | Release (`-O3`), asserts off | Release (`/O2`), asserts off |
| Pool size | 7 workers + caller | 31 workers + caller |
| Conditions | plugged in, idle | plugged in, idle, Best performance mode |

Each JSON result records the build type, compiler, assert state, pool size and power state in its `context` block. All numbers are medians of 5 repetitions. Coefficient of variation is under 2% unless noted.

### Speedup vs. work per element
| iters per element | 2 | 5 | 10 | 20 | 50 | 100 |
|---|---|---|---|---|---|---|
| Mac | 4.5× | 5.0× | 4.8× | 4.9× | 5.1× | **5.5×** |
| Windows | 5.4× | 7.6× | 9.4× | 13.0× | 17.7× | **20.7×** |

The Mac is flat because 8 threads amortize their fixed costs quickly. With 32 threads, Windows needs more work per loop before overhead stops mattering.

### Scaling with worker count (heavy work)
| Workers (+ caller) | 1 | 2 | 4 | 7 | 8 | 16 | 24 | 31 | 32 | 48 | 64 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| Mac (ms) | 136.2 | 98.9 | 65.4 | **48.4** | 48.4 | 48.4 | | | | | |
| Windows (ms) | 192.2 | 140.1 | 84.0 | 52.5 | 48.1 | 34.3 | 25.8 | **21.3** | 21.3 | 21.3 | 21.3 |

Both curves stop improving at hardware threads − 1 workers, which justifies the default pool size. Both also bend earlier, probably once threads spill from performance cores onto efficiency cores (and onto hyperthreads on the i9). Going from 2 to 4 participants on the Mac gives 1.84×; going from 4 to 8 gives only 1.53×. Extra threads still help, just less.

### Chunk size
| chunk | 1 | 4 | 16 | 64 | 256 | 1024 | 4096 | 65536 |
|---|---|---|---|---|---|---|---|---|
| Mac, iters=2 (ms) | 51.7 | 12.8 | 3.18 | 0.93 | 0.31 | 0.23 | 0.23 | 0.22 |
| Windows, iters=2 (ms) | 39.9 | 13.2 | 4.71 | 1.87 | 0.84 | 0.43 | **0.32** | 0.54 |
| Windows, iters=400 (ms) | 97.5 | 92.8 | 91.2 | 90.7 | **90.7** | 91.5 | 94.9 | 172.0 |

Small chunks pay one atomic operation per chunk. Huge chunks starve threads: 2²⁰ / 65536 = **16 chunks for 32 participants**, so half of Windows sits idle (172 vs. 91 ms). The Mac has only 8 participants, so 16 chunks is still enough. Rule: **aim for several chunks per participant.** The auto-chunk overload targets about 8.

### Static vs. dynamic scheduling (uneven work)
| | Dynamic (chunk 64) | Static (one chunk per participant) | Static is |
|---|---|---|---|
| Mac | 29.7 ms | 160.6 ms | **5.4× slower** |
| Windows | 9.85 ms | 65.8 ms | **6.7× slower** |

With a static split, whoever gets the expensive slice decides when the loop finishes. Path tracing has exactly this shape: a few pixels hit glass or lights and cost far more than the rest.

### Thread pool vs. alternatives (1,000 small jobs)
| | Thread per job | `std::async` | `pool.submit` | `pool.enqueue` |
|---|---|---|---|---|
| Mac | 6.55 ms | 3.78 ms | 1.33 ms | **0.79 ms** |
| Windows | 21.0 ms | **0.79 ms** | 1.78 ms | 1.58 ms |

Reusing threads beats creating them by 8–13×. `std::async` depends on the platform: Apple's libc++ starts a thread per call, while MSVC runs it on the Windows system thread pool, which beats ito by 2×. ito's single locked queue is the cost. That's the motivation for the next step (below).

### A side finding: latency vs. throughput
Serial time per `sqrt` step rises with chain length: 0.52 → 2.66 ns on the Mac and 1.15 → 3.79 ns on Windows, from iters=2 to iters=100. Short chains from neighbouring elements overlap in the out-of-order window, so the CPU runs at throughput. Long dependent chains exceed it, so each step waits on the previous one's latency.

## Pitfalls I hit along the way

1. **Benchmarking an unoptimized build.** My first Mac runs were `-O0`. Parallel looked barely faster than serial for small work, and the per-index loop looked 3–4× slower than the range loop. Both "findings" disappeared in a Release build. Fix: the benchmark binary now records its build type and compiler, and the run scripts refuse a non-Release binary.
2. **The compiler deleted my baseline.** The serial benchmarks' output was never read, so the optimizer removed the loop and "serial" took no time. Fix: `benchmark::DoNotOptimize(out.data())` + `benchmark::ClobberMemory()`.
3. **An unfair static split.** The static-scheduling baseline hard-coded 9 participants, which was wrong on the 32-thread machine. Fix: derive it from `pool.size() + 1`, and label the run with its chunk size.
4. **Running a stale binary.** I edited the scaling sweep but benchmarked the old build. Fix: check with `--benchmark_list_tests` before a long run.
5. **A plausible but wrong explanation.** I first blamed thermals for the rising cost per step. Its consistency across machines and repetitions pointed to the CPU itself (see "latency vs. throughput").
6. **Measurement hygiene.** On a fanless laptop, running groups back to back raised the load average and skewed later groups. Fix: breaks between groups, plugged in, idle machine, conditions recorded in the JSON.

## Reproducing

```sh
# macOS
cmake --preset bench && cmake --build --preset bench
./run_bench.sh
```
```bat
:: Windows (cmd)
cmake --preset bench && cmake --build --preset bench
run_bench.bat
```

Results land in `results/<machine>_<timestamp>/`, one JSON file per benchmark group.

## Next steps
- **Per-thread queues + work stealing** to remove the single-lock bottleneck for tiny tasks (the `std::async` gap on Windows).
- Propagate exceptions out of `ParallelFor` instead of terminating.
- Optional `ITO_STATS` build: chunks claimed per participant, time to first chunk.
- Use it as the CPU backend of the path tracer. `ParallelFor2D` over image tiles is the render loop.

## License
This project is licensed under the MIT License - see the [LICENSE.txt](LICENSE.txt) file for details.
