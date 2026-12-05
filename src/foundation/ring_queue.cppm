// Lock-free bounded SPSC ring queue.
//
// Capacity is a compile-time power of two. The producer and the consumer each
// cache the opposite index in their own cache line, so the steady-state push
// and pop paths touch one atomic store plus their own cached value. There is
// no allocation, no blocking, and no exception on the fast path.
export module lume.foundation.ring_queue;

import std;

export namespace lume {

template <typename T, std::size_t Capacity>
class SpscRingQueue {
 public:
  static_assert(Capacity >= 2, "capacity must be at least 2");
  static_assert(std::has_single_bit(Capacity), "capacity must be a power of two");
  static_assert(std::is_default_constructible_v<T>, "T must be default constructible");
  static_assert(std::is_move_assignable_v<T>, "T must be move assignable");

  SpscRingQueue() = default;
  SpscRingQueue(const SpscRingQueue&) = delete;
  SpscRingQueue& operator=(const SpscRingQueue&) = delete;
  SpscRingQueue(SpscRingQueue&&) = delete;
  SpscRingQueue& operator=(SpscRingQueue&&) = delete;

  // Producer thread only.
  [[nodiscard]] auto TryPush(const T& value) noexcept -> bool {
    return TryEmplace(value);
  }

  // Producer thread only.
  [[nodiscard]] auto TryPush(T&& value) noexcept -> bool {
    return TryEmplace(std::move(value));
  }

  // Producer thread only. Constructs the element in place after confirming
  // that a slot is free, so a failed push leaves the queue unchanged.
  template <typename... Args>
  [[nodiscard]] auto TryEmplace(Args&&... args) noexcept -> bool {
    const std::size_t head = head_.load(std::memory_order_relaxed);
    if (head - cached_tail_ == Capacity) {
      cached_tail_ = tail_.load(std::memory_order_acquire);
      if (head - cached_tail_ == Capacity) {
        return false;
      }
    }

    slots_[head & kIndexMask] = T(std::forward<Args>(args)...);
    head_.store(head + 1, std::memory_order_release);
    return true;
  }

  // Consumer thread only.
  [[nodiscard]] auto TryPop(T& out) noexcept -> bool {
    const std::size_t tail = tail_.load(std::memory_order_relaxed);
    if (tail == cached_head_) {
      cached_head_ = head_.load(std::memory_order_acquire);
      if (tail == cached_head_) {
        return false;
      }
    }

    out = std::move(slots_[tail & kIndexMask]);
    tail_.store(tail + 1, std::memory_order_release);
    return true;
  }

  [[nodiscard]] auto Empty() const noexcept -> bool {
    return head_.load(std::memory_order_acquire) == tail_.load(std::memory_order_acquire);
  }

  [[nodiscard]] auto Full() const noexcept -> bool {
    return head_.load(std::memory_order_acquire) - tail_.load(std::memory_order_acquire) ==
           Capacity;
  }

  // Approximate: the other side may change the count concurrently.
  [[nodiscard]] auto Size() const noexcept -> std::size_t {
    return head_.load(std::memory_order_acquire) - tail_.load(std::memory_order_acquire);
  }

  [[nodiscard]] static constexpr auto CapacityValue() noexcept -> std::size_t {
    return Capacity;
  }

 private:
  static constexpr std::size_t kIndexMask = Capacity - 1;
  static constexpr std::size_t kCacheLine = 64;

  // Producer-owned cache line.
  alignas(kCacheLine) std::atomic<std::size_t> head_{0};
  alignas(kCacheLine) std::size_t cached_tail_{0};

  // Consumer-owned cache line.
  alignas(kCacheLine) std::atomic<std::size_t> tail_{0};
  alignas(kCacheLine) std::size_t cached_head_{0};

  // Element storage. Default-constructed once; push assigns into a free slot.
  std::array<T, Capacity> slots_{};
};

}  // namespace lume
