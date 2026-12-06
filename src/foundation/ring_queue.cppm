// Lock-free bounded SPSC ring queue with a runtime capacity.
//
// The requested capacity is rounded up to a power of two (minimum 2) so index
// wrapping is a mask; callers should budget for that rounding. The producer and
// the consumer each cache the opposite index in their own cache line, so the
// steady-state push and pop paths touch one atomic store plus their own cached
// value. There is no allocation after construction, no blocking, and no
// exception on the fast path.
export module lume.foundation.ring_queue;

import std;

export namespace lume {

template <typename T>
class SpscRingQueue {
 public:
  explicit SpscRingQueue(std::size_t capacity)
      : capacity_(std::bit_ceil(std::max<std::size_t>(capacity, 2))),
        mask_(capacity_ - 1),
        slots_(
            static_cast<T*>(::operator new(capacity_ * sizeof(T), std::align_val_t{alignof(T)}))) {
    static_assert(std::is_move_assignable_v<T>, "T must be move assignable");
  }

  SpscRingQueue(const SpscRingQueue&) = delete;
  SpscRingQueue& operator=(const SpscRingQueue&) = delete;
  SpscRingQueue(SpscRingQueue&&) = delete;
  SpscRingQueue& operator=(SpscRingQueue&&) = delete;

  ~SpscRingQueue() {
    const std::size_t tail = tail_.load(std::memory_order_relaxed);
    const std::size_t head = head_.load(std::memory_order_relaxed);
    for (std::size_t index = tail; index != head; ++index) {
      std::destroy_at(slots_ + (index & mask_));
    }
    ::operator delete(slots_, std::align_val_t{alignof(T)});
  }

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
    if (head - cached_tail_ == capacity_) {
      cached_tail_ = tail_.load(std::memory_order_acquire);
      if (head - cached_tail_ == capacity_) {
        return false;
      }
    }

    std::construct_at(slots_ + (head & mask_), std::forward<Args>(args)...);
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

    T* slot = slots_ + (tail & mask_);
    out = std::move(*slot);
    std::destroy_at(slot);
    tail_.store(tail + 1, std::memory_order_release);
    return true;
  }

  // Advisory only: the two atomic loads are not a single snapshot. Do not use
  // this to make a producer decision; use TryPush/TryPop for that.
  [[nodiscard]] auto Empty() const noexcept -> bool {
    return head_.load(std::memory_order_acquire) == tail_.load(std::memory_order_acquire);
  }

  [[nodiscard]] auto Full() const noexcept -> bool {
    return head_.load(std::memory_order_acquire) - tail_.load(std::memory_order_acquire) ==
           capacity_;
  }

 private:
  static constexpr std::size_t kCacheLine = 64;

  // Read-only after construction. Keep these off both the producer and
  // consumer index cache lines.
  alignas(kCacheLine) std::size_t capacity_ = 0;
  alignas(kCacheLine) std::size_t mask_ = 0;
  alignas(kCacheLine) T* slots_ = nullptr;

  // Producer-owned cache line.
  alignas(kCacheLine) std::atomic<std::size_t> head_{0};
  alignas(kCacheLine) std::size_t cached_tail_{0};

  // Consumer-owned cache line.
  alignas(kCacheLine) std::atomic<std::size_t> tail_{0};
  alignas(kCacheLine) std::size_t cached_head_{0};
};

}  // namespace lume
