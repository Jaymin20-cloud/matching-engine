#pragma once

#include <atomic>
#include <functional>
#include <thread>
#include <utility>

namespace matching {

/// Lightweight stop token used by JThread when std::stop_token is unavailable.
class StopToken {
 public:
  [[nodiscard]] bool stop_requested() const {
    return flag_ != nullptr && flag_->load(std::memory_order_acquire);
  }

 private:
  friend class StopSource;
  friend class JThread;
  explicit StopToken(std::atomic<bool>* flag) : flag_(flag) {}
  std::atomic<bool>* flag_{nullptr};
};

/// Stop source paired with JThread.
class StopSource {
 public:
  void request_stop() { stop_.store(true, std::memory_order_release); }
  [[nodiscard]] StopToken token() { return StopToken(&stop_); }

 private:
  std::atomic<bool> stop_{false};
};

/// std::jthread-like worker with cooperative cancellation.
class JThread {
 public:
  JThread() = default;

  template <typename F>
  explicit JThread(F&& f) {
    StopToken token = source_.token();
    thread_ = std::thread([fn = std::forward<F>(f), token]() mutable { fn(token); });
  }

  JThread(const JThread&) = delete;
  JThread& operator=(const JThread&) = delete;
  JThread(JThread&&) = delete;
  JThread& operator=(JThread&&) = delete;

  ~JThread() {
    if (joinable()) {
      request_stop();
      thread_.join();
    }
  }

  /// Signal the worker to stop cooperatively.
  void request_stop() { source_.request_stop(); }

  /// Block until the worker exits.
  void join() {
    if (thread_.joinable()) {
      thread_.join();
    }
  }

  [[nodiscard]] bool joinable() const { return thread_.joinable(); }

 private:
  std::thread thread_;
  StopSource source_;
};

}  // namespace matching
