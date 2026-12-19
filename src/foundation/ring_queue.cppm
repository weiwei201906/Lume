// Lock-free bounded SPSC ring queue with a runtime capacity.
//
// The requested capacity is rounded up to a power of two (minimum 2) so index
// wrapping is a mask; callers should budget for that rounding. The capacity is
// validated before bit_ceil and before allocation: the rounded value must be
// representable and its byte size must fit in std::size_t, which caps requests
// at MaxCapacity(). An invalid capacity throws std::invalid_argument instead of
// invoking undefined behavior. The producer and the consumer each cache the
// opposite index in their own cache line, so the steady-state push and pop
// paths touch one atomic store plus their own cached value. There is no
// allocation after construction, no blocking, and no exception on the fast
// path when T's construction and assignment are non-throwing. TryPush,
// TryEmplace, and TryPop are conditionally noexcept on those operations: if a
// copy, move, or assignment throws, the exception propagates and the queue is
// left unchanged instead of terminating through a noexcept boundary.
module;

#include <limits>
#include <stdexcept>

export module lume.foundation.ring_queue;

import std;

export namespace lume {

template <typename T>
class SpscRingQueue {
 public:
  // Largest supported capacity. It is the largest power of two that bit_ceil can
  // represent and whose element storage does not overflow std::size_t.
  [[nodiscard]] static constexpr auto MaxCapacity() noexcept -> std::size_t {
    constexpr std::size_t kMaxPowerOfTwo = (std::numeric_limits<std::size_t>::max() >> 1U) + 1U;
    const std::size_t max_by_bytes = std::numeric_limits<std::size_t>::max() / sizeof(T);
    return std::bit_floor(std::min(kMaxPowerOfTwo, max_by_bytes));
  }

  // True when `capacity` is accepted by the constructor (0 and 1 round up to
  // the minimum capacity of 2).
  [[nodiscard]] static constexpr auto IsValidCapacity(std::size_t capacity) noexcept -> bool {
    const std::size_t requested = std::max<std::size_t>(capacity, 2);
    return MaxCapacity() >= 2 && requested <= MaxCapacity();
  }

  explicit SpscRingQueue(std::size_t capacity) {
    static_assert(std::is_move_assignable_v<T>, "T must be move assignable");
    if (!IsValidCapacity(capacity)) {
      throw std::invalid_argument("SpscRingQueue capacity exceeds max_size");
    }
    const std::size_t requested = std::max<std::size_t>(capacity, 2);
    capacity_ = std::bit_ceil(requested);
    mask_ = capacity_ - 1;
    slots_ = static_cast<T*>(::operator new(capacity_ * sizeof(T), std::align_val_t{alignof(T)}));
  }

  [[nodiscard]] auto Capacity() const noexcept -> std::size_t {
    return capacity_;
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
  // noexcept exactly when copying T cannot throw.
  [[nodiscard]] auto TryPush(const T& value) noexcept(std::is_nothrow_copy_constructible_v<T>)
      -> bool {
    return TryEmplace(value);
  }

  // Producer thread only.
  // noexcept exactly when moving T cannot throw.
  [[nodiscard]] auto TryPush(T&& value) noexcept(std::is_nothrow_move_constructible_v<T>) -> bool {
    return TryEmplace(std::move(value));
  }

  // Producer thread only. Constructs the element in place after confirming
  // that a slot is free, so a failed push leaves the queue unchanged. If T's
  // constructor throws, the exception propagates: the slot is left
  // unconstructed and head is not advanced, so the queue stays unchanged.
  template <typename... Args>
  [[nodiscard]] auto TryEmplace(Args&&... args) noexcept(
      std::is_nothrow_constructible_v<T, Args...>) -> bool {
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

  // Consumer thread only. If T's move assignment throws, the exception
  // propagates and the element stays queued: the slot is destroyed and tail is
  // advanced only after the assignment succeeds.
  [[nodiscard]] auto TryPop(T& out) noexcept(std::is_nothrow_move_assignable_v<T>) -> bool {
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
