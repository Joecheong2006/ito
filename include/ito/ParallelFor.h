#pragma once

#include <cassert>
#include <cstdint>
#include "ThreadPool.h"
#include "ParallelForRange.h"

namespace ito {
    template <typename F>
    void ParallelFor(
            ThreadPool &pool,
            std::int64_t begin,
            std::int64_t end,
            std::int64_t chunk,
            F &&f)
    {
        ParallelForRange(pool, begin, end, chunk, [&](std::int64_t lo, std::int64_t hi) {
            for (auto i = lo; i < hi; ++i) {
                f(i);
            }
        });
    }
}
