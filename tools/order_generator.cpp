#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <random>
#include <string>
#include <thread>

#include "event.hpp"
#include "feed_handler.hpp"
#include "matching_engine.hpp"
#include "memory_pool.hpp"
#include "order.hpp"
#include "spsc_queue.hpp"

using namespace matching;

namespace {

struct Options {
  std::string symbol{"AAPL"};
  std::size_t num_orders{100000};
  double rate{10000.0};
  uint64_t seed{42};
};

Options parse_args(int argc, char** argv) {
  Options opts;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    auto next = [&](auto& out) {
      if (i + 1 < argc) {
        out = argv[++i];
      }
    };
    if (arg == "--symbol") {
      next(opts.symbol);
    } else if (arg == "--num-orders") {
      opts.num_orders = static_cast<std::size_t>(std::stoull(argv[++i]));
    } else if (arg == "--rate") {
      opts.rate = std::stod(argv[++i]);
    } else if (arg == "--seed") {
      opts.seed = std::stoull(argv[++i]);
    }
  }
  return opts;
}

Order make_order(OrderId id, Side side, OrderType type, Price px, Quantity qty,
                 const std::string& symbol) {
  Order o{};
  o.id = id;
  o.side = side;
  o.type = type;
  o.price = px;
  o.quantity = qty;
  o.status = OrderStatus::New;
  o.set_symbol(symbol.c_str());
  o.timestamp_ns = static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::steady_clock::now().time_since_epoch())
          .count());
  return o;
}

}  // namespace

int main(int argc, char** argv) {
  const Options opts = parse_args(argc, argv);

  MemoryPool<Order> pool;
  SPSCQueue<Order, 65536> input;
  SPSCQueue<Event, 65536> output;
  MatchingEngine engine(pool, input, output);
  FeedHandler feed(pool, input, output, engine);

  std::mt19937_64 rng(opts.seed);
  std::normal_distribution<double> px_dist(100.0, 0.5);
  std::uniform_int_distribution<int> side_dist(0, 1);
  std::uniform_int_distribution<Quantity> qty_dist(1, 50);
  std::uniform_int_distribution<int> type_dist(0, 3);

  const auto interval = std::chrono::duration<double>(1.0 / opts.rate);
  const Price mid = 1000000;  // $100.00

  feed.start();

  std::size_t sent = 0;
  std::size_t trades = 0;
  const auto t0 = std::chrono::steady_clock::now();

  for (std::size_t i = 0; i < opts.num_orders; ++i) {
    const Side side = side_dist(rng) == 0 ? Side::Buy : Side::Sell;
    const double dollars = std::clamp(px_dist(rng), 99.0, 101.0);
    const Price px = static_cast<Price>(dollars * 10000.0);
    const OrderType types[] = {OrderType::Limit, OrderType::Market, OrderType::IOC,
                               OrderType::FOK};
    const OrderType type = types[type_dist(rng)];
    Order o = make_order(i + 1, side, type, type == OrderType::Market ? mid : px,
                         qty_dist(rng), opts.symbol);
    while (!feed.submit_order(o)) {
      std::this_thread::yield();
    }
    ++sent;
    std::this_thread::sleep_for(std::chrono::duration_cast<std::chrono::nanoseconds>(interval));
  }

  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  feed.stop();

  feed.drain_events([&](const Event& e) {
    if (std::holds_alternative<TradeEvent>(e)) {
      ++trades;
    }
  });

  const auto elapsed = std::chrono::steady_clock::now() - t0;
  const auto stats = feed.latency_stats();

  std::cout << "=== Order Generator Summary ===\n";
  std::cout << "Symbol: " << opts.symbol << '\n';
  std::cout << "Orders sent: " << sent << '\n';
  std::cout << "Trades: " << trades << '\n';
  std::cout << "Elapsed: "
            << std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count() << " ms\n";
  std::cout << "Latency p50: " << stats.p50 << " ns\n";
  std::cout << "Latency p99: " << stats.p99 << " ns\n";
  std::cout << "Latency p999: " << stats.p999 << " ns\n";
  std::cout << "Order book top 5:\n";
  engine.book().print_top(5);

  return 0;
}
