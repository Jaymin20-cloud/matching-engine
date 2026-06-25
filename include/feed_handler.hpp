#pragma once

#include <functional>
#include <memory>

#include "event.hpp"
#include "matching_engine.hpp"
#include "memory_pool.hpp"
#include "order.hpp"
#include "spsc_queue.hpp"

namespace matching {

/// Bridges external order flow into the matching engine queues.
class FeedHandler {
 public:
  FeedHandler(MemoryPool<Order>& pool, SPSCQueue<Order>& input, SPSCQueue<Event>& output,
              MatchingEngine& engine);

  /// Submit a new order copy into the engine input queue.
  bool submit_order(const Order& order);

  /// Drain all available output events, invoking callback for each.
  void drain_events(const std::function<void(const Event&)>& callback);

  /// Start the underlying matching engine.
  void start();

  /// Stop the underlying matching engine.
  void stop();

  /// Latency statistics from the engine.
  [[nodiscard]] LatencyStats latency_stats() const;

 private:
  MemoryPool<Order>& pool_;
  SPSCQueue<Order>& input_;
  SPSCQueue<Event>& output_;
  MatchingEngine& engine_;
};

}  // namespace matching
