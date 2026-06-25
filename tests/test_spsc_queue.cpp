#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <thread>

#include "spsc_queue.hpp"

using namespace matching;

TEST_CASE("SPSCQueue single-threaded push/pop", "[spsc]") {
  SPSCQueue<int, 16> q;
  REQUIRE(q.try_push(42));
  int out = 0;
  REQUIRE(q.try_pop(out));
  REQUIRE(out == 42);
  REQUIRE_FALSE(q.try_pop(out));
}

TEST_CASE("SPSCQueue multi-threaded 1M items", "[spsc]") {
  SPSCQueue<uint64_t, 65536> q;
  constexpr uint64_t kCount = 1'000'000;
  std::atomic<uint64_t> sum{0};

  std::thread producer([&] {
    for (uint64_t i = 0; i < kCount; ++i) {
      while (!q.try_push(i)) {
        std::this_thread::yield();
      }
    }
  });

  std::thread consumer([&] {
    uint64_t v = 0;
    uint64_t seen = 0;
    while (seen < kCount) {
      if (q.try_pop(v)) {
        sum.fetch_add(v, std::memory_order_relaxed);
        ++seen;
      } else {
        std::this_thread::yield();
      }
    }
  });

  producer.join();
  consumer.join();

  const uint64_t expected = (kCount - 1) * kCount / 2;
  REQUIRE(sum.load() == expected);
}

TEST_CASE("SPSCQueue full returns false on push", "[spsc]") {
  SPSCQueue<int, 4> q;
  REQUIRE(q.try_push(1));
  REQUIRE(q.try_push(2));
  REQUIRE(q.try_push(3));
  REQUIRE_FALSE(q.try_push(4));
}

TEST_CASE("SPSCQueue empty returns false on pop", "[spsc]") {
  SPSCQueue<int, 4> q;
  int v = 0;
  REQUIRE_FALSE(q.try_pop(v));
}
