#pragma once

#include <atomic>
#include <bit>
#include <cstddef>
#include <type_traits>

namespace matching {

/// Single-producer single-consumer wait-free ring buffer.
template <typename T, std::size_t Capacity = 65536>
class SPSCQueue {
 public:
  static_assert(Capacity > 0, "Capacity must be positive");
  static_assert(std::has_single_bit(Capacity), "Capacity must be a power of 2");
  static_assert(std::is_nothrow_move_constructible_v<T>, "T must be nothrow move constructible");

  SPSCQueue() : head_(0), tail_(0) {}

  SPSCQueue(const SPSCQueue&) = delete;
  SPSCQueue& operator=(const SPSCQueue&) = delete;

  /// Try to enqueue a copy; returns false when full.
  bool try_push(const T& value) {
    const std::size_t tail = tail_.load(std::memory_order_relaxed);
    const std::size_t next = (tail + 1) & mask_;
    if (next == head_.load(std::memory_order_acquire)) {
      return false;
    }
    buffer_[tail] = value;
    tail_.store(next, std::memory_order_release);
    return true;
  }

  /// Try to enqueue by move; returns false when full.
  bool try_push(T&& value) {
    const std::size_t tail = tail_.load(std::memory_order_relaxed);
    const std::size_t next = (tail + 1) & mask_;
    if (next == head_.load(std::memory_order_acquire)) {
      return false;
    }
    buffer_[tail] = std::move(value);
    tail_.store(next, std::memory_order_release);
    return true;
  }

  /// Try to dequeue into out; returns false when empty.
  bool try_pop(T& out) {
    const std::size_t head = head_.load(std::memory_order_relaxed);
    if (head == tail_.load(std::memory_order_acquire)) {
      return false;
    }
    out = std::move(buffer_[head]);
    head_.store((head + 1) & mask_, std::memory_order_release);
    return true;
  }

  /// Approximate number of elements in the queue.
  [[nodiscard]] std::size_t size_approx() const {
    const std::size_t head = head_.load(std::memory_order_acquire);
    const std::size_t tail = tail_.load(std::memory_order_acquire);
    return (tail + Capacity - head) & mask_;
  }

 private:
  static constexpr std::size_t mask_ = Capacity - 1;

  alignas(64) std::atomic<std::size_t> head_;
  alignas(64) std::atomic<std::size_t> tail_;
  alignas(64) T buffer_[Capacity];
};

}  // namespace matching
