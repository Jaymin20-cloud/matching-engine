#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>
#include <type_traits>

namespace matching {

namespace detail {

/// 128-bit tagged pointer head for lock-free stack (ABA protection).
struct alignas(16) TaggedHead {
  std::uintptr_t ptr{0};
  std::uint64_t tag{0};
};

static_assert(sizeof(TaggedHead) == 16, "TaggedHead must be 16 bytes");

}  // namespace detail

/// Thread-safe fixed-size memory pool with lock-free free list.
template <typename T, std::size_t PoolSize = 65536>
class MemoryPool {
 public:
  static_assert(PoolSize > 0, "PoolSize must be positive");
  static_assert(std::is_trivially_destructible_v<T> || std::is_destructible_v<T>,
                "T must be destructible");

  MemoryPool() : storage_(nullptr), allocated_count_(0) {
    const std::size_t bytes = PoolSize * sizeof(T);
    storage_ = static_cast<T*>(std::aligned_alloc(64, bytes));
    if (storage_ == nullptr) {
      throw std::bad_alloc();
    }

    nodes_ = static_cast<FreeNode*>(std::aligned_alloc(64, PoolSize * sizeof(FreeNode)));
    if (nodes_ == nullptr) {
      std::free(storage_);
      throw std::bad_alloc();
    }

    for (std::size_t i = 0; i < PoolSize; ++i) {
      nodes_[i].slot = &storage_[i];
      nodes_[i].next = (i + 1 < PoolSize) ? &nodes_[i + 1] : nullptr;
    }

    free_head_.store({reinterpret_cast<std::uintptr_t>(&nodes_[0]), 0},
                     std::memory_order_relaxed);
  }

  MemoryPool(const MemoryPool&) = delete;
  MemoryPool& operator=(const MemoryPool&) = delete;

  ~MemoryPool() {
    std::free(nodes_);
    std::free(storage_);
  }

  /// Allocate one object from the pool; returns nullptr when exhausted.
  T* allocate() {
    detail::TaggedHead head = free_head_.load(std::memory_order_acquire);
    while (head.ptr != 0) {
      auto* node = reinterpret_cast<FreeNode*>(head.ptr);
      detail::TaggedHead next{reinterpret_cast<std::uintptr_t>(node->next), head.tag + 1};
      if (free_head_.compare_exchange_weak(head, next, std::memory_order_acq_rel,
                                           std::memory_order_acquire)) {
        allocated_count_.fetch_add(1, std::memory_order_relaxed);
        return node->slot;
      }
    }
    return nullptr;
  }

  /// Return an object to the pool.
  void deallocate(T* ptr) {
    if (ptr == nullptr) {
      return;
    }
    FreeNode* node = slot_to_node(ptr);
    detail::TaggedHead head = free_head_.load(std::memory_order_acquire);
    for (;;) {
      node->next = reinterpret_cast<FreeNode*>(head.ptr);
      detail::TaggedHead next{reinterpret_cast<std::uintptr_t>(node), head.tag + 1};
      if (free_head_.compare_exchange_weak(head, next, std::memory_order_acq_rel,
                                           std::memory_order_acquire)) {
        allocated_count_.fetch_sub(1, std::memory_order_relaxed);
        return;
      }
    }
  }

  /// Current number of allocated objects.
  [[nodiscard]] std::size_t size() const {
    return allocated_count_.load(std::memory_order_relaxed);
  }

  [[nodiscard]] std::size_t capacity() const { return PoolSize; }

 private:
  struct FreeNode {
    T* slot{nullptr};
    FreeNode* next{nullptr};
  };

  FreeNode* slot_to_node(T* ptr) {
    const std::size_t index = static_cast<std::size_t>(ptr - storage_);
    return &nodes_[index];
  }

  T* storage_;
  FreeNode* nodes_;
  alignas(64) std::atomic<detail::TaggedHead> free_head_{};
  std::atomic<std::size_t> allocated_count_{0};
};

}  // namespace matching
