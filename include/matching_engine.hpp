#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_set>

#include "jthread_compat.hpp"

#include "event.hpp"
#include "memory_pool.hpp"
#include "order.hpp"
#include "order_book.hpp"
#include "spsc_queue.hpp"

namespace matching {

/// Latency percentile summary in nanoseconds.
struct LatencyStats {
  uint64_t p50{0};
  uint64_t p95{0};
  uint64_t p99{0};
  uint64_t p999{0};
  uint64_t max{0};
  uint64_t sample_count{0};
};

/// Core matching engine running on a dedicated thread.
class MatchingEngine {
 public:
  static constexpr std::size_t kHistogramBuckets = 1000;

  MatchingEngine(MemoryPool<Order>& pool, SPSCQueue<Order>& input, SPSCQueue<Event>& output);

  /// Start the engine thread (affinity on Linux core 2).
  void start();

  /// Signal the engine thread to stop and join.
  void stop();

  /// Snapshot of end-to-end matching latency percentiles.
  [[nodiscard]] LatencyStats get_stats() const;

  /// Access the underlying order book (tests/diagnostics).
  [[nodiscard]] const OrderBook& book() const { return book_; }

 private:
  using Clock = std::chrono::steady_clock;

  uint64_t now_ns() const;
  void record_latency(uint64_t latency_ns);
  bool push_event(Event event);
  bool validate_order(const Order& order, uint64_t ts);
  void reject_order(OrderId id, RejectReason reason, uint64_t ts);
  void emit_fill(Order& order, Quantity fill_qty, uint64_t ts);
  void execute_trade(Order& aggressor, Order& resting, Price trade_price, Quantity qty,
                     uint64_t ts);
  bool can_fully_fill(const Order& order) const;
  void match_order(Order* incoming);
  void process_order(Order order);
  void run_loop(StopToken stop_token);

  MemoryPool<Order>& pool_;
  SPSCQueue<Order>& input_;
  SPSCQueue<Event>& output_;
  OrderBook book_;
  std::unordered_set<OrderId> seen_ids_;

  std::optional<JThread> worker_;
  mutable std::mutex stats_mutex_;
  std::array<uint64_t, kHistogramBuckets> histogram_{};
  uint64_t total_samples_{0};
  uint64_t max_latency_{0};
};

}  // namespace matching
