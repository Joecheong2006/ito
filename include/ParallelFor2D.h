#pragma once

#include <cassert>
#include "ThreadPool.h"
#include "ParallelFor.h"

namespace ito {
    struct Tile {
        int x0, y0, x1, y1;
    };

    template <typename F>
    void ParallelFor2D(
            ThreadPool &pool,
            int width,
            int height,
            int tileWidth,
            int tileHeight,
            F &&f)
    {
        assert(tileWidth >= 1 && tileHeight >= 1);

        if (width <= 0 || height <= 0) {
            return;
        }

        const std::int64_t numTilesX = (width + tileWidth - 1) / tileWidth;
        const std::int64_t numTilesY = (height + tileHeight - 1) / tileHeight;

        ParallelFor(pool, 0, numTilesX * numTilesY, 1, [&](std::int64_t i) {
                    const int x = int(i % numTilesX) * tileWidth;
                    const int y = int(i / numTilesX) * tileHeight;

                    f(Tile{ x, y,
                            std::min(x + tileWidth, width),
                            std::min(y + tileHeight, height) });
                });

    }
}
