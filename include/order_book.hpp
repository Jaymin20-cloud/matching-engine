#pragma once

#include <iostream>
#include <map>
#include <unordered_map>
#include <vector>

#include "order.hpp"

namespace matching {

/// Intrusive doubly-linked list node holding an order pointer (FIFO within level).
struct OrderLink {
  Order* order{nullptr};
  OrderLink* prev{nullptr};
  OrderLink* next{nullptr};
};

/// Aggregated quantity and order queue at a single price.
struct PriceLevel {
  Price price{0};
  Quantity total_quantity{0};
  OrderLink* head{nullptr};
  OrderLink* tail{nullptr};
};

/// Central limit order book with bid/ask sides and O(1) order lookup.
class OrderBook {
 public:
  OrderBook();
  ~OrderBook();

  OrderBook(const OrderBook&) = delete;
  OrderBook& operator=(const OrderBook&) = delete;

  /// Add a resting limit order to the book.
  void add_order(Order* order);

  /// Remove an order by id; returns false if not found.
  bool cancel_order(OrderId id);

  /// Find a resting order by id.
  Order* find_order(OrderId id);

  /// Best bid price, or 0 if empty.
  [[nodiscard]] Price best_bid() const;

  /// Best ask price, or 0 if empty.
  [[nodiscard]] Price best_ask() const;

  /// Total bid quantity at price (0 if level absent).
  [[nodiscard]] Quantity bid_quantity_at(Price price) const;

  /// Total ask quantity at price (0 if level absent).
  [[nodiscard]] Quantity ask_quantity_at(Price price) const;

  /// Remove and return the front order at the best bid.
  Order* pop_best_bid();

  /// Remove and return the front order at the best ask.
  Order* pop_best_ask();

  /// Peek front order at best bid without removal.
  [[nodiscard]] Order* front_best_bid() const;

  /// Peek front order at best ask without removal.
  [[nodiscard]] Order* front_best_ask() const;

  /// Total available quantity on ask side up to max_price (inclusive).
  [[nodiscard]] Quantity available_ask_liquidity(Price max_price) const;

  /// Total available quantity on bid side down to min_price (inclusive).
  [[nodiscard]] Quantity available_bid_liquidity(Price min_price) const;

  /// Print top N price levels to stdout.
  void print_top(int levels = 5) const;

  /// Remove a partially-filled order from the book (internal use).
  void remove_order(Order* order);

  /// Decrease displayed quantity at an order's price level after a partial fill.
  void decrease_level_quantity(Order* order, Quantity qty);

 private:
  using BidMap = std::map<Price, PriceLevel, std::greater<Price>>;
  using AskMap = std::map<Price, PriceLevel>;

  OrderLink* acquire_link();
  void release_link(OrderLink* link);

  void append_to_level(PriceLevel& level, Order* order);
  void remove_from_level(BidMap& side, Price price, Order* order);
  void remove_from_level(AskMap& side, Price price, Order* order);

  BidMap bids_;
  AskMap asks_;
  std::unordered_map<OrderId, Order*> order_index_;
  std::unordered_map<Order*, OrderLink*> link_index_;

  std::vector<OrderLink> link_pool_;
  std::vector<OrderLink*> free_links_;
};

}  // namespace matching
