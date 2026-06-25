# Matching Engine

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
| `matching_engine.hpp` | Dedicated `jthread` matcher with latency histogram |
| `event.hpp` | `std::variant` output events (trades, fills, rejects) |
| `feed_handler.hpp` | Thin adapter between producers and the engine |

## Build

Requires CMake 3.25+, a C++20 compiler, and Ninja (recommended).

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

## Results

Run benchmarks and fill in:

```
## Results — run benchmarks and fill in
```

## What I learned

_Add notes after running tests and benchmarks._
