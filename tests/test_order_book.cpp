#include <catch2/catch_test_macros.hpp>

#include <memory>

#include "memory_pool.hpp"
#include "order.hpp"
#include "order_book.hpp"

using namespace matching;

namespace {

Order* make_order(MemoryPool<Order>& pool, OrderId id, Side side, Price price, Quantity qty) {
  Order* o = pool.allocate();
  REQUIRE(o != nullptr);
  o->id = id;
  o->side = side;
  o->price = price;
  o->quantity = qty;
  o->filled_quantity = 0;
  o->type = OrderType::Limit;
  o->status = OrderStatus::New;
  o->set_symbol("AAPL");
  return o;
}

}  // namespace

TEST_CASE("OrderBook best bid and ask", "[order_book]") {
  MemoryPool<Order> pool;
  OrderBook book;

  Order* buy = make_order(pool, 1, Side::Buy, 10000, 10);
  Order* sell = make_order(pool, 2, Side::Sell, 10100, 5);
  book.add_order(buy);
  book.add_order(sell);

  REQUIRE(book.best_bid() == 10000);
  REQUIRE(book.best_ask() == 10100);
  REQUIRE(book.bid_quantity_at(10000) == 10);
  REQUIRE(book.ask_quantity_at(10100) == 5);
}

TEST_CASE("OrderBook cancel removes order and updates quantity", "[order_book]") {
  MemoryPool<Order> pool;
  OrderBook book;

  Order* buy = make_order(pool, 10, Side::Buy, 10000, 20);
  book.add_order(buy);
  REQUIRE(book.bid_quantity_at(10000) == 20);

  REQUIRE(book.cancel_order(10));
  REQUIRE(book.find_order(10) == nullptr);
  REQUIRE(book.bid_quantity_at(10000) == 0);
  REQUIRE(book.best_bid() == 0);
  REQUIRE_FALSE(book.cancel_order(10));
}

TEST_CASE("OrderBook FIFO at same price level", "[order_book]") {
  MemoryPool<Order> pool;
  OrderBook book;

  Order* first = make_order(pool, 1, Side::Buy, 10000, 5);
  Order* second = make_order(pool, 2, Side::Buy, 10000, 7);
  book.add_order(first);
  book.add_order(second);

  REQUIRE(book.bid_quantity_at(10000) == 12);
  Order* front = book.front_best_bid();
  REQUIRE(front != nullptr);
  REQUIRE(front->id == 1);

  Order* popped = book.pop_best_bid();
  REQUIRE(popped->id == 1);
  front = book.front_best_bid();
  REQUIRE(front != nullptr);
  REQUIRE(front->id == 2);
}

TEST_CASE("OrderBook lookup by id", "[order_book]") {
  MemoryPool<Order> pool;
  OrderBook book;

  Order* order = make_order(pool, 42, Side::Sell, 10200, 3);
  book.add_order(order);

  Order* found = book.find_order(42);
  REQUIRE(found != nullptr);
  REQUIRE(found->price == 10200);
  REQUIRE(found->quantity == 3);
  REQUIRE(book.find_order(99) == nullptr);
}
