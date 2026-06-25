#pragma once

#include <cstdint>
#include <cstring>
#include <iostream>
#include <variant>

#include "order.hpp"

namespace matching {

/// Reason an order was rejected.
enum class RejectReason : uint8_t {
  InvalidPrice,
  InvalidQuantity,
  OrderNotFound,
  DuplicateOrderId,
  NoLiquidity,
  InsufficientLiquidity,
  SelfTrade,
  WouldCross,
};

/// Trade execution between two orders.
struct TradeEvent {
  OrderId buyer_order_id{0};
  OrderId seller_order_id{0};
  Price price{0};
  Quantity quantity{0};
  uint64_t timestamp_ns{0};
  char symbol[8]{};
};

/// Order accepted into the matching engine.
struct OrderAcceptedEvent {
  OrderId order_id{0};
  uint64_t timestamp_ns{0};
};

/// Order cancelled (user or engine initiated).
struct OrderCancelledEvent {
  OrderId order_id{0};
  uint64_t timestamp_ns{0};
};

/// Order rejected with reason.
struct OrderRejectedEvent {
  OrderId order_id{0};
  RejectReason reason{RejectReason::InvalidPrice};
  uint64_t timestamp_ns{0};
};

/// Order fill notification (partial or complete).
struct OrderFilledEvent {
  OrderId order_id{0};
  Quantity filled_qty{0};
  Quantity remaining_qty{0};
  uint64_t timestamp_ns{0};
};

using Event = std::variant<TradeEvent, OrderAcceptedEvent, OrderCancelledEvent, OrderRejectedEvent,
                           OrderFilledEvent>;

/// Print a human-readable representation of an event to stdout.
inline void print_event(const Event& event) {
  std::visit(
      [](const auto& e) {
        using E = std::decay_t<decltype(e)>;
        if constexpr (std::is_same_v<E, TradeEvent>) {
          std::cout << "Trade buyer=" << e.buyer_order_id << " seller=" << e.seller_order_id
                    << " price=" << e.price << " qty=" << e.quantity << " ts=" << e.timestamp_ns
                    << " sym=" << e.symbol << '\n';
        } else if constexpr (std::is_same_v<E, OrderAcceptedEvent>) {
          std::cout << "Accepted id=" << e.order_id << " ts=" << e.timestamp_ns << '\n';
        } else if constexpr (std::is_same_v<E, OrderCancelledEvent>) {
          std::cout << "Cancelled id=" << e.order_id << " ts=" << e.timestamp_ns << '\n';
        } else if constexpr (std::is_same_v<E, OrderRejectedEvent>) {
          std::cout << "Rejected id=" << e.order_id << " reason=" << static_cast<int>(e.reason)
                    << " ts=" << e.timestamp_ns << '\n';
        } else if constexpr (std::is_same_v<E, OrderFilledEvent>) {
          std::cout << "Filled id=" << e.order_id << " filled=" << e.filled_qty
                    << " remaining=" << e.remaining_qty << " ts=" << e.timestamp_ns << '\n';
        }
      },
      event);
}

}  // namespace matching
