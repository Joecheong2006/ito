#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <ito/ParallelFor2D.h>
#include <ito/ThreadPool.h>

using namespace ito;

#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::fprintf(stderr, "FAILED: %s (%s:%d)\n", #cond, __FILE__, __LINE__); \
            std::abort();                                                  \
        }                                                                  \
    } while (0)

// Every pixel is covered exactly once, tiles are in bounds and non-empty,
// and the number of tiles is right.
static void check_coverage(ThreadPool& pool, int w, int h, int tw, int th) {
    std::vector<std::atomic<int>> hits(static_cast<std::size_t>(w > 0 && h > 0 ? w * h : 0));
    std::atomic<int> tileCount{0};

    ParallelFor2D(pool, w, h, tw, th, [&](const auto &t) {
        CHECK(0 <= t.x0 && t.x0 < t.x1 && t.x1 <= w);   // in bounds and non-empty
        CHECK(0 <= t.y0 && t.y0 < t.y1 && t.y1 <= h);
        CHECK(t.x1 - t.x0 <= tw && t.y1 - t.y0 <= th);  // never bigger than a tile
        tileCount.fetch_add(1, std::memory_order_relaxed);
        for (int y = t.y0; y < t.y1; ++y)
            for (int x = t.x0; x < t.x1; ++x)
                hits[static_cast<std::size_t>(y * w + x)].fetch_add(1, std::memory_order_relaxed);
    });

    for (auto& c : hits) CHECK(c == 1);                 // no gaps, no overlaps

    int expectedTiles = (w > 0 && h > 0) ? ((w + tw - 1) / tw) * ((h + th - 1) / th) : 0;
    CHECK(tileCount == expectedTiles);
}

static void test_divisible()      { ThreadPool p; check_coverage(p, 256, 256, 32, 32); }
static void test_non_divisible()  { ThreadPool p; check_coverage(p, 1000, 700, 64, 64); }   // clipped edge tiles
static void test_non_square()     { ThreadPool p; check_coverage(p, 640, 360, 48, 20); }   // different tile w/h
static void test_smaller_than_tile() { ThreadPool p; check_coverage(p, 10, 10, 64, 64); }
static void test_single_pixel()   { ThreadPool p; check_coverage(p, 1, 1, 16, 16); }
static void test_wide_and_tall()  { ThreadPool p; check_coverage(p, 1000, 1, 16, 16);
                                                  check_coverage(p, 1, 1000, 16, 16); }
static void test_tile_size_one()  { ThreadPool p; check_coverage(p, 37, 23, 1, 1); }       // every pixel its own tile
static void test_single_worker()  { ThreadPool p(1); check_coverage(p, 300, 200, 32, 32); }

static void test_zero_size() {
    ThreadPool p;
    std::atomic<int> calls{0};
    ParallelFor2D(p, 0, 100, 16, 16, [&](const auto &) { calls++; });
    ParallelFor2D(p, 100, 0, 16, 16, [&](const auto &) { calls++; });
    ParallelFor2D(p, -5, 100, 16, 16, [&](const auto &) { calls++; });
    CHECK(calls == 0);
}

// The renderer pattern: each tile writes only its own pixels to a shared image, without atomics.
// ThreadSanitizer confirms that tiles never overlap.
static void test_plain_image_write() {
    ThreadPool p;
    const int w = 800, h = 600;
    std::vector<float> image(w * h, -1.0f);
    ParallelFor2D(p, w, h, 32, 32, [&](const auto &t) {
        for (int y = t.y0; y < t.y1; ++y)
            for (int x = t.x0; x < t.x1; ++x)
                image[y * w + x] = float(x + y);
    });
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            CHECK(image[y * w + x] == float(x + y));
}

int main() {
    test_divisible();
    test_non_divisible();
    test_non_square();
    test_smaller_than_tile();
    test_single_pixel();
    test_wide_and_tall();
    test_tile_size_one();
    test_single_worker();
    test_zero_size();
    test_plain_image_write();
    std::puts("All stage 5 tests passed.");
}
