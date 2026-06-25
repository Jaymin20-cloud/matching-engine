#pragma once

#include <cstdint>
#include <cstring>

namespace matching {

using OrderId = uint64_t;
using Price = int64_t;      // 1 unit = 0.01 cents; $1.00 = 10000
using Quantity = uint64_t;

/// Buy or sell side of an order.
enum class Side : uint32_t { Buy, Sell };

/// Order type determines matching behavior.
enum class OrderType : uint32_t { Limit, Market, IOC, FOK, PostOnly };

/// Lifecycle status of an order.
enum class OrderStatus : uint32_t { New, PartiallyFilled, Filled, Cancelled, Rejected };

/// Fixed 64-byte order record (one cache line).
struct Order {
  OrderId id{0};
  Price price{0};
  Quantity quantity{0};
  Quantity filled_quantity{0};
  Side side{Side::Buy};
  OrderType type{OrderType::Limit};
  OrderStatus status{OrderStatus::New};
  uint32_t pad0{0};
  uint64_t timestamp_ns{0};
  char symbol[8]{};

  /// Remaining unfilled quantity.
  [[nodiscard]] Quantity remaining() const {
    return quantity > filled_quantity ? quantity - filled_quantity : 0;
  }

  /// Top 32 bits encode session id for self-trade prevention.
  [[nodiscard]] uint32_t session_id() const {
    return static_cast<uint32_t>(id >> 32U);
  }

  void set_symbol(const char* sym) {
    std::memset(symbol, 0, sizeof(symbol));
    if (sym != nullptr) {
      std::strncpy(symbol, sym, sizeof(symbol) - 1);
    }
  }
};

static_assert(sizeof(Order) == 64, "Order must be exactly 64 bytes");

}  // namespace matching
