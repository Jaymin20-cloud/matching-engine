#include "matching_engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <mutex>
#include <spdlog/spdlog.h>

#ifdef __linux__
#include <pthread.h>
#include <sched.h>
#endif

namespace matching {

namespace {

uint64_t bucket_index(uint64_t latency_ns) {
  if (latency_ns < 1000) {
    return latency_ns;
  }
  // Log-spaced buckets from 1 us upward.
  const double us = static_cast<double>(latency_ns) / 1000.0;
  const double log_us = std::log10(std::max(us, 1.0));
  const std::size_t idx = 1000 + static_cast<std::size_t>(log_us * 100.0);
  return std::min<uint64_t>(idx, MatchingEngine::kHistogramBuckets - 1);
}

}  // namespace

MatchingEngine::MatchingEngine(MemoryPool<Order>& pool, SPSCQueue<Order>& input,
                               SPSCQueue<Event>& output)
    : pool_(pool), input_(input), output_(output) {}

uint64_t MatchingEngine::now_ns() const {
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          Clock::now().time_since_epoch())
          .count());
}

void MatchingEngine::record_latency(uint64_t latency_ns) {
  const uint64_t idx = bucket_index(latency_ns);
  std::lock_guard lock(stats_mutex_);
  ++histogram_[idx];
  ++total_samples_;
  max_latency_ = std::max(max_latency_, latency_ns);
}

bool MatchingEngine::push_event(Event event) {
  for (int attempt = 0; attempt < 1000; ++attempt) {
    if (output_.try_push(std::move(event))) {
      return true;
    }
    std::this_thread::yield();
  }
  return false;
}

void MatchingEngine::reject_order(OrderId id, RejectReason reason, uint64_t ts) {
  OrderRejectedEvent evt{};
  evt.order_id = id;
  evt.reason = reason;
  evt.timestamp_ns = ts;
  push_event(evt);
}

bool MatchingEngine::validate_order(const Order& order, uint64_t ts) {
  if (order.quantity == 0) {
    reject_order(order.id, RejectReason::InvalidQuantity, ts);
    return false;
  }
  if ((order.type == OrderType::Limit || order.type == OrderType::PostOnly) && order.price <= 0) {
    reject_order(order.id, RejectReason::InvalidPrice, ts);
    return false;
  }
  if (seen_ids_.contains(order.id)) {
    reject_order(order.id, RejectReason::DuplicateOrderId, ts);
    return false;
  }
  seen_ids_.insert(order.id);
  return true;
}

void MatchingEngine::emit_fill(Order& order, Quantity fill_qty, uint64_t ts) {
  order.filled_quantity += fill_qty;
  if (order.filled_quantity >= order.quantity) {
    order.status = OrderStatus::Filled;
  } else {
    order.status = OrderStatus::PartiallyFilled;
  }
  OrderFilledEvent evt{};
  evt.order_id = order.id;
  evt.filled_qty = fill_qty;
  evt.remaining_qty = order.remaining();
  evt.timestamp_ns = ts;
  push_event(evt);
}

void MatchingEngine::execute_trade(Order& aggressor, Order& resting, Price trade_price,
                                   Quantity qty, uint64_t ts) {
  emit_fill(aggressor, qty, ts);
  emit_fill(resting, qty, ts);

  TradeEvent trade{};
  if (aggressor.side == Side::Buy) {
    trade.buyer_order_id = aggressor.id;
    trade.seller_order_id = resting.id;
  } else {
    trade.buyer_order_id = resting.id;
    trade.seller_order_id = aggressor.id;
  }
  trade.price = trade_price;
  trade.quantity = qty;
  trade.timestamp_ns = ts;
  std::memcpy(trade.symbol, aggressor.symbol, sizeof(trade.symbol));
  push_event(trade);

  book_.decrease_level_quantity(&resting, qty);
  if (resting.remaining() == 0) {
    book_.remove_order(&resting);
    pool_.deallocate(&resting);
  }
}

bool MatchingEngine::can_fully_fill(const Order& order) const {
  const Quantity needed = order.remaining();
  if (order.side == Side::Buy) {
    const Price limit = order.type == OrderType::Market ? std::numeric_limits<Price>::max()
                                                        : order.price;
    return book_.available_ask_liquidity(limit) >= needed;
  }
  const Price limit = order.type == OrderType::Market ? std::numeric_limits<Price>::min()
                                                      : order.price;
  return book_.available_bid_liquidity(limit) >= needed;
}

void MatchingEngine::match_order(Order* incoming) {
  const uint64_t ts = now_ns();

  if (incoming->type == OrderType::PostOnly) {
    const bool would_cross =
        (incoming->side == Side::Buy && book_.best_ask() > 0 &&
         incoming->price >= book_.best_ask()) ||
        (incoming->side == Side::Sell && book_.best_bid() > 0 &&
         incoming->price <= book_.best_bid());
    if (would_cross) {
      incoming->status = OrderStatus::Rejected;
      reject_order(incoming->id, RejectReason::WouldCross, ts);
      pool_.deallocate(incoming);
      return;
    }
  }

  if (incoming->type == OrderType::FOK && !can_fully_fill(*incoming)) {
    incoming->status = OrderStatus::Rejected;
    reject_order(incoming->id, RejectReason::InsufficientLiquidity, ts);
    pool_.deallocate(incoming);
    return;
  }

  if (incoming->type == OrderType::Market) {
    if ((incoming->side == Side::Buy && book_.best_ask() == 0) ||
        (incoming->side == Side::Sell && book_.best_bid() == 0)) {
      incoming->status = OrderStatus::Rejected;
      reject_order(incoming->id, RejectReason::NoLiquidity, ts);
      pool_.deallocate(incoming);
      return;
    }
  }

  OrderAcceptedEvent accepted{};
  accepted.order_id = incoming->id;
  accepted.timestamp_ns = ts;
  push_event(accepted);

  while (incoming->remaining() > 0) {
    Order* resting = nullptr;
    if (incoming->side == Side::Buy) {
      resting = book_.front_best_ask();
      if (resting == nullptr) {
        break;
      }
      if ((incoming->type == OrderType::Limit || incoming->type == OrderType::PostOnly) &&
          resting->price > incoming->price) {
        break;
      }
    } else {
      resting = book_.front_best_bid();
      if (resting == nullptr) {
        break;
      }
      if ((incoming->type == OrderType::Limit || incoming->type == OrderType::PostOnly) &&
          resting->price < incoming->price) {
        break;
      }
    }

    if (incoming->session_id() == resting->session_id()) {
      book_.cancel_order(resting->id);
      OrderCancelledEvent cancel_evt{};
      cancel_evt.order_id = resting->id;
      cancel_evt.timestamp_ns = ts;
      push_event(cancel_evt);
      pool_.deallocate(resting);
      incoming->status = OrderStatus::Rejected;
      reject_order(incoming->id, RejectReason::SelfTrade, ts);
      pool_.deallocate(incoming);
      return;
    }

    const Quantity trade_qty = std::min(incoming->remaining(), resting->remaining());
    const Price trade_price = resting->price;
    execute_trade(*incoming, *resting, trade_price, trade_qty, ts);
  }

  if (incoming->remaining() == 0) {
    pool_.deallocate(incoming);
    return;
  }

  if (incoming->type == OrderType::Limit || incoming->type == OrderType::PostOnly) {
    book_.add_order(incoming);
    return;
  }

  // Market / IOC: cancel remainder.
  if (incoming->type == OrderType::IOC || incoming->type == OrderType::Market) {
    incoming->status = OrderStatus::Cancelled;
    OrderCancelledEvent cancel_evt{};
    cancel_evt.order_id = incoming->id;
    cancel_evt.timestamp_ns = ts;
    push_event(cancel_evt);
    pool_.deallocate(incoming);
    return;
  }

  pool_.deallocate(incoming);
}

void MatchingEngine::process_order(Order order) {
  const uint64_t start = order.timestamp_ns != 0 ? order.timestamp_ns : now_ns();
  Order* slot = pool_.allocate();
  if (slot == nullptr) {
    reject_order(order.id, RejectReason::InvalidQuantity, start);
    record_latency(now_ns() - start);
    return;
  }
  *slot = order;
  if (!validate_order(*slot, start)) {
    pool_.deallocate(slot);
    record_latency(now_ns() - start);
    return;
  }
  match_order(slot);
  record_latency(now_ns() - start);
}

void MatchingEngine::run_loop(StopToken stop_token) {
#ifdef __linux__
  cpu_set_t cpuset;
  CPU_ZERO(&cpuset);
  CPU_SET(2, &cpuset);
  if (pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuset) != 0) {
    spdlog::warn("Failed to set CPU affinity to core 2");
  }
#endif

  Order order{};
  while (!stop_token.stop_requested()) {
    if (input_.try_pop(order)) {
      process_order(order);
    } else {
      std::this_thread::yield();
    }
  }

  while (input_.try_pop(order)) {
    process_order(order);
  }
}

void MatchingEngine::start() {
  worker_.emplace([this](StopToken st) { run_loop(st); });
}

void MatchingEngine::stop() {
  if (worker_.has_value()) {
    worker_->request_stop();
    worker_->join();
    worker_.reset();
  }
}

LatencyStats MatchingEngine::get_stats() const {
  std::lock_guard lock(stats_mutex_);
  LatencyStats stats{};
  stats.sample_count = total_samples_;
  stats.max = max_latency_;
  if (total_samples_ == 0) {
    return stats;
  }

  auto percentile = [&](double pct) -> uint64_t {
    const uint64_t target = static_cast<uint64_t>(
        std::ceil(pct * static_cast<double>(total_samples_)));
    uint64_t seen = 0;
    for (std::size_t i = 0; i < histogram_.size(); ++i) {
      seen += histogram_[i];
      if (seen >= target) {
        if (i < 1000) {
          return i;
        }
        const double us = std::pow(10.0, static_cast<double>(i - 1000) / 100.0);
        return static_cast<uint64_t>(us * 1000.0);
      }
    }
    return max_latency_;
  };

  stats.p50 = percentile(0.50);
  stats.p95 = percentile(0.95);
  stats.p99 = percentile(0.99);
  stats.p999 = percentile(0.999);
  return stats;
}

}  // namespace matching
