#pragma once

#include <algorithm>
#include <cassert>
#include <atomic>
#include <cstdint>
#include "Latch.h"
#include "ThreadPool.h"

namespace ito {
    template <typename F>
    void ParallelFor(
            ThreadPool &pool,
            std::int64_t begin,
            std::int64_t end,
            F &&f,
            std::int64_t chunk = 1)
    {
        assert(chunk >= 1);

        if (begin >= end) {
            return;
        }

        std::int64_t numHelpers = (end - begin + chunk - 1) / chunk;
        numHelpers = std::min<std::int64_t>(pool.size(), numHelpers - 1);

        Latch latch(static_cast<std::size_t>(numHelpers));

        std::atomic<std::int64_t> next{begin};

        auto work = [&] {
            while (true) {
                std::int64_t i = next.fetch_add(chunk);
                if (i >= end) {
                    return;
                }

                std::int64_t stop = std::min(i + chunk, end);
                while (i < stop) {
                    f(i++);
                }
            }
        };

        for (std::int64_t i = 0; i < numHelpers; ++i) {
            pool.enqueue([&] {
                        work();
                        latch.countDown();
                    });
        }

        work();
        latch.wait();
    }
}
