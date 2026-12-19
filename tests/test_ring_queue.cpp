import std;
import lume;

namespace {

constexpr std::size_t kTestCapacity = 8;

class NonDefault {
 public:
  explicit NonDefault(int value) noexcept : value_(value) {}

  NonDefault(const NonDefault&) = delete;
  NonDefault& operator=(const NonDefault&) = delete;
  NonDefault(NonDefault&&) = default;
  NonDefault& operator=(NonDefault&&) = default;

  [[nodiscard]] auto Value() const noexcept -> int {
    return value_;
  }

 private:
  int value_;
};

auto TestNonDefault() -> bool {
  lume::SpscRingQueue<NonDefault> queue(2);
  if (!queue.TryEmplace(7)) {
    return false;
  }
  NonDefault value(0);
  return queue.TryPop(value) && value.Value() == 7;
}

// The operations stay noexcept for the queue's existing value types: a
// nothrow-movable T keeps the fast path free of exception specifications.
auto TestNoexceptContract() -> bool {
  using IntQueue = lume::SpscRingQueue<int>;
  static_assert(noexcept(std::declval<IntQueue&>().TryPush(std::declval<const int&>())));
  static_assert(noexcept(std::declval<IntQueue&>().TryPush(std::declval<int&&>())));
  static_assert(noexcept(std::declval<IntQueue&>().TryEmplace(2)));
  static_assert(noexcept(std::declval<IntQueue&>().TryPop(std::declval<int&>())));

  using NonDefaultQueue = lume::SpscRingQueue<NonDefault>;
  static_assert(noexcept(std::declval<NonDefaultQueue&>().TryPush(std::declval<NonDefault&&>())));
  static_assert(noexcept(std::declval<NonDefaultQueue&>().TryEmplace(2)));
  static_assert(noexcept(std::declval<NonDefaultQueue&>().TryPop(std::declval<NonDefault&>())));
  return true;
}

auto TestFifo() -> bool {
  lume::SpscRingQueue<int> queue(kTestCapacity);
  for (int i = 0; i < 8; ++i) {
    if (!queue.TryPush(i)) {
      return false;
    }
  }
  if (!queue.Full()) {
    return false;
  }
  if (queue.TryPush(8)) {
    return false;
  }

  for (int i = 0; i < 8; ++i) {
    int value = -1;
    if (!queue.TryPop(value) || value != i) {
      return false;
    }
  }
  return queue.Empty();
}

auto TestWraparound() -> bool {
  lume::SpscRingQueue<int> queue(kTestCapacity);
  int next_push = 0;
  int next_pop = 0;
  for (int round = 0; round < 1000; ++round) {
    for (int i = 0; i < 5; ++i) {
      if (!queue.TryPush(next_push++)) {
        return false;
      }
    }
    for (int i = 0; i < 5; ++i) {
      int value = -1;
      if (!queue.TryPop(value) || value != next_pop++) {
        return false;
      }
    }
  }
  return true;
}

// Capacity is validated before bit_ceil and before allocation: representable
// power-of-two requests are rounded up and reported, while unrepresentable or
// overflowing requests throw instead of triggering undefined behavior.
auto TestCapacityValidation() -> bool {
  {
    lume::SpscRingQueue<int> queue(3);
    if (queue.Capacity() != 4) {
      return false;
    }
    for (int i = 0; i < 4; ++i) {
      if (!queue.TryPush(i)) {
        return false;
      }
    }
    if (queue.TryPush(4)) {
      return false;
    }
  }
  {
    const lume::SpscRingQueue<int> zero(0);
    const lume::SpscRingQueue<int> one(1);
    if (zero.Capacity() != 2 || one.Capacity() != 2) {
      return false;
    }
  }

  constexpr std::size_t kMaxInt = lume::SpscRingQueue<int>::MaxCapacity();
  constexpr std::size_t kMaxWide = lume::SpscRingQueue<std::uint64_t>::MaxCapacity();
  static_assert(kMaxInt >= 2 && (kMaxInt & (kMaxInt - 1)) == 0);
  static_assert(kMaxWide >= 2 && (kMaxWide & (kMaxWide - 1)) == 0);
  static_assert(kMaxInt <= std::numeric_limits<std::size_t>::max() / sizeof(int));
  static_assert(kMaxWide <= std::numeric_limits<std::size_t>::max() / sizeof(std::uint64_t));
  if (kMaxWide > kMaxInt) {
    return false;
  }

  const auto valid = [](std::size_t capacity) {
    return lume::SpscRingQueue<int>::IsValidCapacity(capacity);
  };
  if (!valid(2) || !valid(kMaxInt)) {
    return false;
  }
  if (valid(kMaxInt + 1) || valid(std::numeric_limits<std::size_t>::max()) ||
      valid((std::numeric_limits<std::size_t>::max() / 2) + 1)) {
    return false;
  }

  // Unrepresentable capacity is rejected before std::bit_ceil is reached.
  bool threw = false;
  try {
    const lume::SpscRingQueue<int> queue(std::numeric_limits<std::size_t>::max());
    (void)queue;
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  if (!threw) {
    return false;
  }

  // A capacity just above the representable/allocatable maximum is rejected
  // before the allocation is attempted.
  threw = false;
  try {
    const lume::SpscRingQueue<int> queue(kMaxInt + 1);
    (void)queue;
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  if (!threw) {
    return false;
  }

  // 2^63 elements of a 4-byte type cannot be allocated within std::size_t.
  threw = false;
  try {
    const lume::SpscRingQueue<int> queue(std::size_t{1} << ((sizeof(std::size_t) * 8U) - 1U));
    (void)queue;
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  return threw;
}

}  // namespace

auto main() -> int {
  if (!TestFifo() || !TestWraparound() || !TestNonDefault() || !TestNoexceptContract() ||
      !TestCapacityValidation()) {
    return 1;
  }
  std::println("test_ring_queue: ok");
  return 0;
}
