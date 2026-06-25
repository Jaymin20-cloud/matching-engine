#include <benchmark/benchmark.h>

#include <atomic>
#include <random>
#include <thread>
#include <vector>

#include "matching_engine.hpp"
#include "memory_pool.hpp"
#include "order.hpp"
#include "spsc_queue.hpp"

using namespace matching;

namespace {

constexpr std::size_t kCap = 65536;
constexpr Price kMinPx = 990000;   // $99.00
constexpr Price kMaxPx = 1010000;  // $101.00

Order make_bench_order(OrderId id, Side side, Price px, Quantity qty) {
  Order o{};
  o.id = id;
  o.side = side;
  o.type = OrderType::Limit;
  o.price = px;
  o.quantity = qty;
  o.status = OrderStatus::New;
  o.set_symbol("BENCH");
  return o;
}

void set_throughput_counters(benchmark::State& state, std::size_t ops) {
  state.counters["items_per_sec"] = benchmark::Counter(static_cast<double>(ops),
                                                       benchmark::Counter::kIsRate);
  state.counters["latency_ns"] = benchmark::Counter(1.0, benchmark::Counter::kAvgIterations);
}

}  // namespace

static void BM_LimitOrderInsert(benchmark::State& state) {
  MemoryPool<Order> pool;
  SPSCQueue<Order, kCap> input;
  SPSCQueue<Event, kCap> output;
  MatchingEngine engine(pool, input, output);
  engine.start();

  std::mt19937_64 rng(42);
  std::uniform_int_distribution<Price> px_dist(kMinPx, kMaxPx);
  std::uniform_int_distribution<Quantity> qty_dist(1, 100);

  for (auto _ : state) {
    state.PauseTiming();
    while (input.size_approx() > 0) {
      std::this_thread::yield();
    }
    state.ResumeTiming();

    std::size_t sent = 0;
    for (std::size_t i = 0; i < 1'000'000; ++i) {
      const Side side = (i % 2 == 0) ? Side::Buy : Side::Sell;
      Order o = make_bench_order(i + 1, side, px_dist(rng), qty_dist(rng));
      while (!input.try_push(o)) {
        std::this_thread::yield();
      }
      ++sent;
    }
    state.SetItemsProcessed(sent);
    set_throughput_counters(state, sent);
  }

  engine.stop();
}
BENCHMARK(BM_LimitOrderInsert)->Unit(benchmark::kMillisecond)->Iterations(1);

static void BM_MatchingThroughput(benchmark::State& state) {
  MemoryPool<Order> pool;
  SPSCQueue<Order, kCap> input;
  SPSCQueue<Event, kCap> output;
  MatchingEngine engine(pool, input, output);
  engine.start();

  for (OrderId i = 1; i <= 1000; ++i) {
    const Side side = (i % 2 == 0) ? Side::Sell : Side::Buy;
    const Price px = kMinPx + static_cast<Price>((i % 20) * 100);
    Order o = make_bench_order(i, side, px, 10);
    while (!input.try_push(o)) {
      std::this_thread::yield();
    }
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(50));

  for (auto _ : state) {
    std::size_t sent = 0;
    for (OrderId i = 1001; i <= 101000; ++i) {
      Order o = make_bench_order(i, Side::Buy, kMaxPx, 1);
      while (!input.try_push(o)) {
        std::this_thread::yield();
      }
      ++sent;
    }
    state.SetItemsProcessed(sent);
    set_throughput_counters(state, sent);
  }

  engine.stop();
}
BENCHMARK(BM_MatchingThroughput)->Unit(benchmark::kMillisecond)->Iterations(1);

static void BM_SPSCQueueThroughput(benchmark::State& state) {
  SPSCQueue<uint64_t, 65536> q;
  constexpr std::size_t kOps = 10'000'000;

  for (auto _ : state) {
    std::atomic<bool> done{false};
    std::thread consumer([&] {
      uint64_t v = 0;
      std::size_t count = 0;
      while (count < kOps) {
        if (q.try_pop(v)) {
          ++count;
        }
      }
      done.store(true, std::memory_order_release);
    });

    for (std::size_t i = 0; i < kOps; ++i) {
      while (!q.try_push(i)) {
      }
    }

    while (!done.load(std::memory_order_acquire)) {
      std::this_thread::yield();
    }
    consumer.join();
    state.SetItemsProcessed(kOps);
    set_throughput_counters(state, kOps);
  }
}
BENCHMARK(BM_SPSCQueueThroughput)->Unit(benchmark::kMillisecond)->Iterations(1);

static void BM_MemoryPoolAllocate(benchmark::State& state) {
  MemoryPool<Order, 65536> pool;
  std::vector<Order*> ptrs;
  ptrs.reserve(65536);

  for (auto _ : state) {
    ptrs.clear();
    for (std::size_t i = 0; i < 65536; ++i) {
      Order* p = pool.allocate();
      benchmark::DoNotOptimize(p);
      ptrs.push_back(p);
    }
    for (Order* p : ptrs) {
      pool.deallocate(p);
    }
    state.SetItemsProcessed(65536);
    set_throughput_counters(state, 65536);
  }
}
BENCHMARK(BM_MemoryPoolAllocate)->Unit(benchmark::kNanosecond);

static void BM_RawNewDelete(benchmark::State& state) {
  std::vector<Order*> ptrs;
  ptrs.reserve(65536);
  for (auto _ : state) {
    ptrs.clear();
    for (std::size_t i = 0; i < 65536; ++i) {
      Order* p = new Order();
      benchmark::DoNotOptimize(p);
      ptrs.push_back(p);
    }
    for (Order* p : ptrs) {
      delete p;
    }
    state.SetItemsProcessed(65536);
    set_throughput_counters(state, 65536);
  }
}
BENCHMARK(BM_RawNewDelete)->Unit(benchmark::kNanosecond);

BENCHMARK_MAIN();
