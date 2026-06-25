#include "feed_handler.hpp"

#include <chrono>
#include <cstring>

namespace matching {

FeedHandler::FeedHandler(MemoryPool<Order>& pool, SPSCQueue<Order>& input,
                         SPSCQueue<Event>& output, MatchingEngine& engine)
    : pool_(pool), input_(input), output_(output), engine_(engine) {
  (void)pool_;
}

bool FeedHandler::submit_order(const Order& order) {
  Order copy = order;
  if (copy.timestamp_ns == 0) {
    copy.timestamp_ns = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
  }
  return input_.try_push(copy);
}

void FeedHandler::drain_events(const std::function<void(const Event&)>& callback) {
  Event event;
  while (output_.try_pop(event)) {
    callback(event);
  }
}

void FeedHandler::start() { engine_.start(); }

void FeedHandler::stop() { engine_.stop(); }

LatencyStats FeedHandler::latency_stats() const { return engine_.get_stats(); }

}  // namespace matching
