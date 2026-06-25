#include <chrono>
#include <iostream>
#include <thread>

#include "matching_engine.hpp"
#include "memory_pool.hpp"
#include "order.hpp"
#include "spsc_queue.hpp"

using namespace matching;

namespace {

void send_order(SPSCQueue<Order, 65536>& input, OrderId id, Side side, Price px, Quantity qty) {
  Order o{};
  o.id = id;
  o.side = side;
  o.type = OrderType::Limit;
  o.price = px;
  o.quantity = qty;
  o.set_symbol("LAT");
  o.timestamp_ns = static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::steady_clock::now().time_since_epoch())
          .count());
  while (!input.try_push(o)) {
    std::this_thread::yield();
  }
}

}  // namespace

int main() {
  MemoryPool<Order> pool;
  SPSCQueue<Order, 65536> input;
  SPSCQueue<Event, 65536> output;
  MatchingEngine engine(pool, input, output);
  engine.start();

  constexpr int kPairs = 10'000;
  for (int i = 0; i < kPairs; ++i) {
    send_order(input, static_cast<OrderId>(i * 2 + 1), Side::Sell, 10000, 10);
    send_order(input, static_cast<OrderId>(i * 2 + 2), Side::Buy, 10000, 10);
  }

  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  engine.stop();

  const LatencyStats stats = engine.get_stats();
  std::cout << "samples=" << stats.sample_count << '\n';
  std::cout << "p50_ns=" << stats.p50 << '\n';
  std::cout << "p95_ns=" << stats.p95 << '\n';
  std::cout << "p99_ns=" << stats.p99 << '\n';
  std::cout << "p999_ns=" << stats.p999 << '\n';
  std::cout << "max_ns=" << stats.max << '\n';
  return 0;
}
