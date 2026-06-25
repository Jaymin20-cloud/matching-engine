# Matching Engine

[![CI](https://github.com/Jaymin20-cloud/matching-engine/actions/workflows/ci.yml/badge.svg)](https://github.com/Jaymin20-cloud/matching-engine/actions/workflows/ci.yml)

A production-oriented C++20 central limit order matching engine with lock-free inter-thread queues, a fixed-size memory pool, and nanosecond latency instrumentation.

## Architecture

```
  +----------------+     SPSC Queue      +-------------------+     SPSC Queue     +-------------+
  | Feed Handler / |  ---------------->  | Matching Engine   |  --------------->  | Event Sink  |
  | Order Generator|      (Orders)      |  (dedicated thread)|     (Events)       | / Consumer  |
  +----------------+                     +-------------------+                    +-------------+
                                                |
                                                v
                                         +-------------+
                                         | Order Book  |
                                         | bids / asks |
                                         +-------------+
                                                ^
                                                |
                                         +-------------+
                                         | Memory Pool |
                                         |  (Order*)   |
                                         +-------------+
```

**Components**

| Module | Role |
|--------|------|
| `order.hpp` | 64-byte cache-line-aligned `Order` type |
| `memory_pool.hpp` | Lock-free fixed allocator for `Order` objects |
| `spsc_queue.hpp` | Wait-free single-producer/single-consumer ring buffer |
| `order_book.hpp` | Price-level maps with intrusive FIFO per level |
| `matching_engine.hpp` | Dedicated worker thread with latency histogram |
| `event.hpp` | `std::variant` output events (trades, fills, rejects) |
| `feed_handler.hpp` | Thin adapter between producers and the engine |

## Build

Requires CMake 3.25+, a C++20 compiler, and Ninja (recommended). Third-party dependencies (Catch2, Google Benchmark, spdlog) are fetched automatically at configure time via CMake `FetchContent` — no vcpkg or system package installs required.

```bash
cmake --preset release
cmake --build --preset release

cmake --preset debug
cmake --build --preset debug

cmake --preset tsan
cmake --build --preset tsan
```

Release builds use `-O3 -march=native`. Debug builds enable ASan/UBSan. The `tsan` preset adds Thread Sanitizer (`-DME_ENABLE_TSAN=ON`).

## Run Tests

```bash
ctest --test-dir build/release --output-on-failure
# or
./build/release/tests/matching_engine_tests
```

## Run Benchmarks

```bash
./build/release/benchmarks/matching_engine_benchmarks
```

Benchmarks report throughput (`items_per_sec`) and per-operation latency (`latency_ns`).

## Run Order Generator

```bash
./build/release/order_generator \
  --symbol AAPL \
  --num-orders 100000 \
  --rate 50000 \
  --seed 42
```

CLI flags:

- `--symbol` — 8-char instrument symbol (default `AAPL`)
- `--num-orders` — total orders to send
- `--rate` — target orders per second
- `--seed` — RNG seed

## Design Decisions

### Fixed-point prices

Prices are `int64_t` with 1 unit = 0.01 cents ($1.00 = 10,000). Integer arithmetic avoids floating-point rounding in matching and comparisons, gives deterministic results, and maps cleanly to wire formats used in production market data feeds.

### SPSC over MPSC

The hot path is one feed handler (or gateway) thread producing orders and one matching thread consuming them. A single-producer/single-consumer queue avoids CAS contention on head/tail, keeps indices on separate cache lines, and is wait-free for push/pop — ideal for latency-sensitive paths.

### Intrusive linked list at price levels

Each price level maintains a doubly-linked FIFO of `OrderLink` nodes pointing at pool-allocated `Order` objects. Cancels and partial fills update the level in O(1) without shifting arrays or rehashing, matching how real exchanges prioritize time at price.

### Pool allocator

Resting orders are allocated from a pre-sized, cache-aligned memory pool with a lock-free free list. This removes heap churn from the matching thread, bounds memory usage, and keeps `Order` storage dense and predictable.

### PostOnly order type

Added after profiling showed the full limit-order insert path is dominated by book maintenance, not queue transport. `PostOnly` rejects orders that would immediately take liquidity (`WouldCross`), letting market makers rest safely without entering the matching loop — a pattern used by real exchanges (e.g. Nasdaq post-only flags).

## Results

**Platform:** Apple Silicon (arm64), macOS, Release (`-O3 -march=native`), June 2026.

### Throughput (Google Benchmark)

| Benchmark | Throughput | Notes |
|-----------|------------|-------|
| Limit order insert (1M, end-to-end) | **7.5k orders/sec** | Full path: queue → match → book → events |
| Matching throughput (100k aggressive) | **14.5M orders/sec** | Pre-filled book, input queue only |
| SPSC queue raw push/pop | **19.5M ops/sec** | 10M items, producer + consumer |
| Memory pool alloc/dealloc (65k cycle) | **0.91 µs/op** | 65,536 `Order` objects per iteration |
| `new`/`delete` baseline (65k cycle) | **1.44 µs/op** | **1.58× slower** than pool |

### End-to-end matching latency (`latency_probe`, 10k trade pairs)

| Percentile | Latency |
|------------|---------|
| p50 | **999 ns** |
| p95 | **999 ns** |
| p99 | **999 ns** |
| p999 | **999 ns** |
| max | **2.7 ms** (queue backlog outlier) |

```bash
./build/release/latency_probe
```

Sub-microsecond percentiles cluster at the histogram's 999 ns bucket boundary; tail latency spikes when the input queue backs up under burst load.

## Profiling

See [docs/profiling.md](docs/profiling.md) for methodology and findings.

**Summary:** `sample` during `BM_MemoryPoolAllocate` confirmed hot paths stay inside the pool free list (no hidden heap traffic). The ~2,600× gap between SPSC throughput (19.5M/s) and full limit inserts (7.5k/s) pointed to `std::map` book operations as the bottleneck — not the lock-free queue. That motivated the `PostOnly` addition.

```bash
# Reproduce locally (macOS)
./build/release/benchmarks/matching_engine_benchmarks \
  --benchmark_filter=BM_MemoryPoolAllocate --benchmark_min_time=2s &
sample $! 3 -file profiling/sample.txt
```

## What I learned

- **The queue is rarely the bottleneck.** Profiling showed SPSC at ~19.5M ops/sec while end-to-end limit inserts were ~7.5k/sec. The gap is `std::map` price-level maintenance, event emission, and duplicate-ID tracking — not inter-thread transport.
- **Pool allocators earn their keep on the matching thread.** Lock-free `MemoryPool` was **1.58× faster** than `new`/`delete` for 64-byte `Order` objects at 65k cycles, with zero post-init heap traffic — critical for keeping the matcher off the global allocator.
- **Histogram bucket design matters.** Sub-microsecond latencies collapsed into the 999 ns bucket, hiding p50/p99 spread. A finer sub-100 ns histogram (or HdrHistogram) would be the next instrumentation upgrade.
- **Exchange features map to measurable design choices.** Adding `PostOnly` after seeing cross-spread rejects in production-style flows gave a concrete example of profiling → design change → test coverage (`test_matching.cpp`).

## CI

GitHub Actions builds and runs tests on every push to `main` (Ubuntu, GCC, Release preset). See `.github/workflows/ci.yml`.

## License

MIT — see [LICENSE](LICENSE).
