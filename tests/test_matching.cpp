#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <thread>
#include <vector>

#include "event.hpp"
#include "matching_engine.hpp"
#include "memory_pool.hpp"
#include "order.hpp"
#include "spsc_queue.hpp"

using namespace matching;

namespace {

constexpr std::size_t kQueueCap = 65536;

Order make_incoming(OrderId id, Side side, OrderType type, Price price, Quantity qty,
                    uint32_t session = 1) {
  Order o{};
  o.id = (static_cast<OrderId>(session) << 32U) | static_cast<OrderId>(id);
  o.side = side;
  o.type = type;
  o.price = price;
  o.quantity = qty;
  o.filled_quantity = 0;
  o.status = OrderStatus::New;
  o.set_symbol("AAPL");
  o.timestamp_ns = static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::steady_clock::now().time_since_epoch())
          .count());
  return o;
}

struct EngineHarness {
  MemoryPool<Order> pool;
  SPSCQueue<Order, kQueueCap> input;
  SPSCQueue<Event, kQueueCap> output;
  MatchingEngine engine{pool, input, output};
  std::vector<Event> events;

  void start() { engine.start(); }

  void stop() { engine.stop(); }

  void send(const Order& order) {
    REQUIRE(input.try_push(order));
  }

  void drain() {
    Event e;
    while (output.try_pop(e)) {
      events.push_back(e);
    }
  }

  std::size_t trade_count() const {
    std::size_t n = 0;
    for (const auto& e : events) {
      if (std::holds_alternative<TradeEvent>(e)) {
        ++n;
      }
    }
    return n;
  }
};

}  // namespace

TEST_CASE("Full fill exact quantity", "[matching]") {
  EngineHarness h;
  h.start();

  h.send(make_incoming(1, Side::Sell, OrderType::Limit, 10000, 10, 1));
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  h.drain();

  h.send(make_incoming(2, Side::Buy, OrderType::Limit, 10000, 10, 2));
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  h.stop();
  h.drain();

  REQUIRE(h.trade_count() == 1);
  const auto& trade = std::get<TradeEvent>(h.events.back());
  REQUIRE(trade.quantity == 10);
  REQUIRE(trade.price == 10000);
}

TEST_CASE("Partial fill leaves resting remainder", "[matching]") {
  EngineHarness h;
  h.start();

  h.send(make_incoming(1, Side::Sell, OrderType::Limit, 10000, 5, 1));
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  h.drain();

  h.send(make_incoming(2, Side::Buy, OrderType::Limit, 10000, 10, 2));
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  h.stop();
  h.drain();

  REQUIRE(h.trade_count() == 1);
  REQUIRE(h.engine.book().best_bid() == 10000);
  REQUIRE(h.engine.book().bid_quantity_at(10000) == 5);
}

TEST_CASE("Market order fills multiple levels", "[matching]") {
  EngineHarness h;
  h.start();

  h.send(make_incoming(1, Side::Sell, OrderType::Limit, 10000, 5, 1));
  h.send(make_incoming(2, Side::Sell, OrderType::Limit, 10100, 5, 1));
  std::this_thread::sleep_for(std::chrono::milliseconds(10));
  h.drain();

  h.send(make_incoming(3, Side::Buy, OrderType::Market, 0, 8, 2));
  std::this_thread::sleep_for(std::chrono::milliseconds(10));
  h.stop();
  h.drain();

  REQUIRE(h.trade_count() >= 2);
}

TEST_CASE("IOC cancels unfilled remainder", "[matching]") {
  EngineHarness h;
  h.start();

  h.send(make_incoming(1, Side::Sell, OrderType::Limit, 10000, 5, 1));
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  h.drain();

  h.send(make_incoming(2, Side::Buy, OrderType::IOC, 10000, 10, 2));
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  h.stop();
  h.drain();

  bool cancelled = false;
  for (const auto& e : h.events) {
    if (std::holds_alternative<OrderCancelledEvent>(e)) {
      const auto& c = std::get<OrderCancelledEvent>(e);
      if (c.order_id == ((static_cast<OrderId>(2) << 32U) | 2)) {
        cancelled = true;
      }
    }
  }
  REQUIRE(cancelled);
  REQUIRE(h.engine.book().best_bid() == 0);
}

TEST_CASE("FOK rejects insufficient liquidity", "[matching]") {
  EngineHarness h;
  h.start();

  h.send(make_incoming(1, Side::Sell, OrderType::Limit, 10000, 5, 1));
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  h.drain();

  h.send(make_incoming(2, Side::Buy, OrderType::FOK, 10000, 10, 2));
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  h.stop();
  h.drain();

  bool rejected = false;
  for (const auto& e : h.events) {
    if (std::holds_alternative<OrderRejectedEvent>(e)) {
      const auto& r = std::get<OrderRejectedEvent>(e);
      if (r.reason == RejectReason::InsufficientLiquidity) {
        rejected = true;
      }
    }
  }
  REQUIRE(rejected);
}

TEST_CASE("FOK fills when liquidity exists", "[matching]") {
  EngineHarness h;
  h.start();

  h.send(make_incoming(1, Side::Sell, OrderType::Limit, 10000, 10, 1));
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  h.drain();

  h.send(make_incoming(2, Side::Buy, OrderType::FOK, 10000, 10, 2));
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  h.stop();
  h.drain();

  REQUIRE(h.trade_count() == 1);
  REQUIRE(h.engine.book().best_ask() == 0);
}

TEST_CASE("Self-trade prevention", "[matching]") {
  EngineHarness h;
  h.start();

  const uint32_t session = 7;
  h.send(make_incoming(1, Side::Sell, OrderType::Limit, 10000, 5, session));
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  h.drain();

  h.send(make_incoming(2, Side::Buy, OrderType::Limit, 10000, 5, session));
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  h.stop();
  h.drain();

  bool self_trade = false;
  for (const auto& e : h.events) {
    if (std::holds_alternative<OrderRejectedEvent>(e)) {
      const auto& r = std::get<OrderRejectedEvent>(e);
      if (r.reason == RejectReason::SelfTrade) {
        self_trade = true;
      }
    }
  }
  REQUIRE(self_trade);
}

TEST_CASE("Duplicate order id rejected", "[matching]") {
  EngineHarness h;
  h.start();

  const OrderId shared_id = (static_cast<OrderId>(1) << 32U) | 1U;
  Order first = make_incoming(1, Side::Sell, OrderType::Limit, 10000, 5, 1);
  first.id = shared_id;
  h.send(first);
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  h.drain();

  Order second = make_incoming(2, Side::Buy, OrderType::Limit, 10000, 5, 2);
  second.id = shared_id;
  h.send(second);
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  h.stop();
  h.drain();

  bool dup = false;
  for (const auto& e : h.events) {
    if (std::holds_alternative<OrderRejectedEvent>(e)) {
      const auto& r = std::get<OrderRejectedEvent>(e);
      if (r.reason == RejectReason::DuplicateOrderId) {
        dup = true;
      }
    }
  }
  REQUIRE(dup);
}

TEST_CASE("PostOnly rejects when order would cross spread", "[matching]") {
  EngineHarness h;
  h.start();

  h.send(make_incoming(1, Side::Sell, OrderType::Limit, 10000, 5, 1));
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  h.drain();

  h.send(make_incoming(2, Side::Buy, OrderType::PostOnly, 10000, 5, 2));
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  h.stop();
  h.drain();

  bool would_cross = false;
  for (const auto& e : h.events) {
    if (std::holds_alternative<OrderRejectedEvent>(e)) {
      const auto& r = std::get<OrderRejectedEvent>(e);
      if (r.reason == RejectReason::WouldCross) {
        would_cross = true;
      }
    }
  }
  REQUIRE(would_cross);
  REQUIRE(h.engine.book().best_ask() == 10000);
}

TEST_CASE("PostOnly rests when price does not cross", "[matching]") {
  EngineHarness h;
  h.start();

  h.send(make_incoming(1, Side::Sell, OrderType::Limit, 10000, 5, 1));
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  h.drain();

  h.send(make_incoming(2, Side::Buy, OrderType::PostOnly, 9900, 5, 2));
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  h.stop();
  h.drain();

  REQUIRE(h.engine.book().best_bid() == 9900);
  REQUIRE(h.engine.book().best_ask() == 10000);
}
