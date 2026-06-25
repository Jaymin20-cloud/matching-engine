#include "order_book.hpp"

#include <iomanip>
#include <stdexcept>

namespace matching {

OrderBook::OrderBook() {
  link_pool_.resize(65536);
  free_links_.reserve(link_pool_.size());
  for (auto& link : link_pool_) {
    free_links_.push_back(&link);
  }
}

OrderBook::~OrderBook() = default;

OrderLink* OrderBook::acquire_link() {
  if (free_links_.empty()) {
    throw std::runtime_error("OrderBook link pool exhausted");
  }
  OrderLink* link = free_links_.back();
  free_links_.pop_back();
  link->order = nullptr;
  link->prev = nullptr;
  link->next = nullptr;
  return link;
}

void OrderBook::release_link(OrderLink* link) {
  link->order = nullptr;
  link->prev = nullptr;
  link->next = nullptr;
  free_links_.push_back(link);
}

void OrderBook::append_to_level(PriceLevel& level, Order* order) {
  OrderLink* link = acquire_link();
  link->order = order;
  if (level.head == nullptr) {
    level.head = level.tail = link;
  } else {
    level.tail->next = link;
    link->prev = level.tail;
    level.tail = link;
  }
  link_index_[order] = link;
  // Intentional: level.total_quantity tracks aggregate resting qty.
  level.total_quantity += order->remaining();
}

void OrderBook::add_order(Order* order) {
  if (order == nullptr) {
    return;
  }

  if (order->side == Side::Buy) {
    PriceLevel& level = bids_[order->price];
    level.price = order->price;
    append_to_level(level, order);
  } else {
    PriceLevel& level = asks_[order->price];
    level.price = order->price;
    append_to_level(level, order);
  }
  order_index_[order->id] = order;
}

void OrderBook::remove_from_level(BidMap& side, Price price, Order* order) {
  auto it = side.find(price);
  if (it == side.end()) {
    return;
  }
  PriceLevel& level = it->second;
  OrderLink* link = link_index_.at(order);
  if (link->prev != nullptr) {
    link->prev->next = link->next;
  } else {
    level.head = link->next;
  }
  if (link->next != nullptr) {
    link->next->prev = link->prev;
  } else {
    level.tail = link->prev;
  }
  if (level.total_quantity >= order->remaining()) {
    level.total_quantity -= order->remaining();
  } else {
    level.total_quantity = 0;
  }
  link_index_.erase(order);
  release_link(link);
  if (level.head == nullptr) {
    side.erase(it);
  }
}

void OrderBook::remove_from_level(AskMap& side, Price price, Order* order) {
  auto it = side.find(price);
  if (it == side.end()) {
    return;
  }
  PriceLevel& level = it->second;
  OrderLink* link = link_index_.at(order);
  if (link->prev != nullptr) {
    link->prev->next = link->next;
  } else {
    level.head = link->next;
  }
  if (link->next != nullptr) {
    link->next->prev = link->prev;
  } else {
    level.tail = link->prev;
  }
  if (level.total_quantity >= order->remaining()) {
    level.total_quantity -= order->remaining();
  } else {
    level.total_quantity = 0;
  }
  link_index_.erase(order);
  release_link(link);
  if (level.head == nullptr) {
    side.erase(it);
  }
}

bool OrderBook::cancel_order(OrderId id) {
  Order* order = find_order(id);
  if (order == nullptr) {
    return false;
  }
  remove_order(order);
  order_index_.erase(id);
  order->status = OrderStatus::Cancelled;
  return true;
}

void OrderBook::remove_order(Order* order) {
  if (order->side == Side::Buy) {
    remove_from_level(bids_, order->price, order);
  } else {
    remove_from_level(asks_, order->price, order);
  }
}

void OrderBook::decrease_level_quantity(Order* order, Quantity qty) {
  if (order->side == Side::Buy) {
    auto it = bids_.find(order->price);
    if (it != bids_.end() && it->second.total_quantity >= qty) {
      it->second.total_quantity -= qty;
    }
  } else {
    auto it = asks_.find(order->price);
    if (it != asks_.end() && it->second.total_quantity >= qty) {
      it->second.total_quantity -= qty;
    }
  }
}

Order* OrderBook::find_order(OrderId id) {
  auto it = order_index_.find(id);
  return it == order_index_.end() ? nullptr : it->second;
}

Price OrderBook::best_bid() const {
  return bids_.empty() ? 0 : bids_.begin()->first;
}

Price OrderBook::best_ask() const {
  return asks_.empty() ? 0 : asks_.begin()->first;
}

Quantity OrderBook::bid_quantity_at(Price price) const {
  auto it = bids_.find(price);
  return it == bids_.end() ? 0 : it->second.total_quantity;
}

Quantity OrderBook::ask_quantity_at(Price price) const {
  auto it = asks_.find(price);
  return it == asks_.end() ? 0 : it->second.total_quantity;
}

Order* OrderBook::front_best_bid() const {
  if (bids_.empty()) {
    return nullptr;
  }
  const PriceLevel& level = bids_.begin()->second;
  return level.head != nullptr ? level.head->order : nullptr;
}

Order* OrderBook::front_best_ask() const {
  if (asks_.empty()) {
    return nullptr;
  }
  const PriceLevel& level = asks_.begin()->second;
  return level.head != nullptr ? level.head->order : nullptr;
}

Order* OrderBook::pop_best_bid() {
  if (bids_.empty()) {
    return nullptr;
  }
  auto it = bids_.begin();
  PriceLevel& level = it->second;
  if (level.head == nullptr) {
    bids_.erase(it);
    return nullptr;
  }
  OrderLink* link = level.head;
  Order* order = link->order;
  level.head = link->next;
  if (level.head != nullptr) {
    level.head->prev = nullptr;
  } else {
    level.tail = nullptr;
  }
  if (level.total_quantity >= order->remaining()) {
    level.total_quantity -= order->remaining();
  }
  link_index_.erase(order);
  release_link(link);
  if (level.head == nullptr) {
    bids_.erase(it);
  }
  order_index_.erase(order->id);
  return order;
}

Order* OrderBook::pop_best_ask() {
  if (asks_.empty()) {
    return nullptr;
  }
  auto it = asks_.begin();
  PriceLevel& level = it->second;
  if (level.head == nullptr) {
    asks_.erase(it);
    return nullptr;
  }
  OrderLink* link = level.head;
  Order* order = link->order;
  level.head = link->next;
  if (level.head != nullptr) {
    level.head->prev = nullptr;
  } else {
    level.tail = nullptr;
  }
  if (level.total_quantity >= order->remaining()) {
    level.total_quantity -= order->remaining();
  }
  link_index_.erase(order);
  release_link(link);
  if (level.head == nullptr) {
    asks_.erase(it);
  }
  order_index_.erase(order->id);
  return order;
}

Quantity OrderBook::available_ask_liquidity(Price max_price) const {
  Quantity total = 0;
  for (const auto& [price, level] : asks_) {
    if (price > max_price) {
      break;
    }
    total += level.total_quantity;
  }
  return total;
}

Quantity OrderBook::available_bid_liquidity(Price min_price) const {
  Quantity total = 0;
  for (const auto& [price, level] : bids_) {
    if (price < min_price) {
      break;
    }
    total += level.total_quantity;
  }
  return total;
}

void OrderBook::print_top(int levels) const {
  std::cout << std::setw(12) << "BID_QTY" << std::setw(12) << "BID_PX" << " | "
            << std::setw(12) << "ASK_PX" << std::setw(12) << "ASK_QTY" << '\n';

  auto bid_it = bids_.begin();
  auto ask_it = asks_.begin();
  for (int i = 0; i < levels; ++i) {
    if (bid_it == bids_.end() && ask_it == asks_.end()) {
      break;
    }
    if (bid_it != bids_.end()) {
      std::cout << std::setw(12) << bid_it->second.total_quantity << std::setw(12)
                << bid_it->first;
      ++bid_it;
    } else {
      std::cout << std::setw(12) << "" << std::setw(12) << "";
    }
    std::cout << " | ";
    if (ask_it != asks_.end()) {
      std::cout << std::setw(12) << ask_it->first << std::setw(12)
                << ask_it->second.total_quantity;
      ++ask_it;
    }
    std::cout << '\n';
  }
}

}  // namespace matching
