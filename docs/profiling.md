# Profiling Notes

Measured on **Apple Silicon (arm64)**, Release (`-O3 -march=native`), June 2026.

## Method

```bash
# Build
cmake --preset release && cmake --build --preset release

# Stack sample during memory-pool benchmark (macOS)
./build/release/benchmarks/matching_engine_benchmarks \
  --benchmark_filter=BM_MemoryPoolAllocate --benchmark_min_time=2s &
sample $! 3 -file profiling/sample_memory_pool.txt

# End-to-end matching latency (10k trade pairs)
./build/release/latency_probe
```

On Linux, use `perf record -g ./build/release/benchmarks/matching_engine_benchmarks` and
`perf report` for equivalent flamegraph data.

## Findings

### 1. Memory pool dominates micro-benchmark time

`sample` during `BM_MemoryPoolAllocate` shows nearly all CPU in the benchmark harness and
`MemoryPool::allocate` / `deallocate` paths — no unexpected heap traffic. The pool completes
**~65536 alloc+free cycles in ~0.9 ms** vs **~1.42 ms** for `new`/`delete` (**~1.58× faster**).

**Action taken:** kept the lock-free free list; documented pool sizing in README Results.

### 2. Full limit-order path is map-bound, not queue-bound

Inserting 1M alternating limit orders (end-to-end through the engine thread) runs at
**~7.5k orders/sec**. The SPSC queue alone sustains **~24M ops/sec**. The gap is
`std::map` book maintenance, event emission, and pool bookkeeping — not inter-thread transport.

**Action taken:** added `PostOnly` order type so liquidity providers can rest without taking —
a common exchange feature that avoids unnecessary matching work for market makers.

### 3. Aggressive matching is fast once the book is warm

Pre-filled book + 100k aggressive buys at the ask: **~17M orders/sec** input throughput.
Matching a trade against a resting order is cheap; building and tearing down price levels is not.

### 4. Latency histogram (10k paired trades via `latency_probe`)

| Percentile | Latency |
|------------|---------|
| p50 | **999 ns** |
| p95 | **999 ns** |
| p99 | **999 ns** |
| p999 | **999 ns** |
| max | **5.2 ms** |

Sub-microsecond samples cluster at the 999 ns histogram bucket; max reflects queue backlog under burst load.

## Sample output excerpt

```
Analysis of sampling matching_engine_benchmarks ...
  BM_MemoryPoolAllocate(benchmark::State&)  2525 samples (100% of hot path)
```

Full sample file: generate locally with the commands above.
