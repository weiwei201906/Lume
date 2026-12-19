// Contract tests for SpscRingQueue with a T whose copy, move, or assignment can
// throw. TryPush/TryEmplace/TryPop are conditionally noexcept on the matching
// operation: a throwing operation propagates its exception instead of
// terminating, and the queue is left unchanged.
#include "test_support.h"

import std;
import lume;

namespace {

template <typename Callback>
auto Throws(const Callback& callback) -> bool {
  try {
    callback();
  } catch (const std::runtime_error&) {
    return true;
  }
  return false;
}

// A value type whose copy, move, and assignment can each be armed to throw.
// `live` counts constructed instances so a failed operation can be checked for
// leaks or double destruction. The throwing move operations are the subject of
// this test, so the usual advice to mark them noexcept does not apply.
// NOLINTBEGIN(cppcoreguidelines-noexcept-move-operations,
//             performance-noexcept-move-constructor)
class ThrowingValue {
 public:
  static inline bool throw_on_int = false;
  static inline bool throw_on_copy = false;
  static inline bool throw_on_move = false;
  static inline bool throw_on_assign = false;
  static inline int live = 0;
  static inline int copies = 0;
  static inline int moves = 0;
  static inline int assigns = 0;

  explicit ThrowingValue(int value) : value_(value) {
    if (throw_on_int) {
      throw std::runtime_error("value constructor");
    }
    ++live;
  }

  ThrowingValue(const ThrowingValue& other) : value_(other.value_) {
    ++copies;
    if (throw_on_copy) {
      throw std::runtime_error("copy constructor");
    }
    ++live;
  }

  ThrowingValue(ThrowingValue&& other) : value_(other.value_) {
    ++moves;
    if (throw_on_move) {
      throw std::runtime_error("move constructor");
    }
    ++live;
  }

  ThrowingValue& operator=(const ThrowingValue& other) {
    if (this == &other) {
      return *this;
    }
    ++assigns;
    if (throw_on_assign) {
      throw std::runtime_error("copy assignment");
    }
    value_ = other.value_;
    return *this;
  }

  ThrowingValue& operator=(ThrowingValue&& other) {
    if (this == &other) {
      return *this;
    }
    ++assigns;
    if (throw_on_assign) {
      throw std::runtime_error("move assignment");
    }
    value_ = other.value_;
    return *this;
  }

  ~ThrowingValue() {
    --live;
  }

  [[nodiscard]] auto Value() const noexcept -> int {
    return value_;
  }

  static void Reset() {
    throw_on_int = false;
    throw_on_copy = false;
    throw_on_move = false;
    throw_on_assign = false;
    live = 0;
    copies = 0;
    moves = 0;
    assigns = 0;
  }

 private:
  int value_;
};

// NOLINTEND(cppcoreguidelines-noexcept-move-operations,
//           performance-noexcept-move-constructor)

// Copying can throw, but moving, construction from int, and move assignment are
// noexcept. The queue's noexcept specification must follow each operation
// separately instead of treating the whole type as throwing.
class ThrowingCopyOnly {
 public:
  explicit ThrowingCopyOnly(int value) noexcept : value_(value) {}

  ThrowingCopyOnly(const ThrowingCopyOnly& other) : value_(other.value_) {
    throw std::runtime_error("copy constructor");
  }

  ThrowingCopyOnly(ThrowingCopyOnly&& other) noexcept : value_(other.value_) {}

  ThrowingCopyOnly& operator=(const ThrowingCopyOnly&) = delete;

  ThrowingCopyOnly& operator=(ThrowingCopyOnly&& other) noexcept {
    if (this != &other) {
      value_ = other.value_;
    }
    return *this;
  }

  ~ThrowingCopyOnly() = default;

  [[nodiscard]] auto Value() const noexcept -> int {
    return value_;
  }

 private:
  int value_;
};

LUME_TEST(noexcept_contract_matches_each_operation) {
  using IntQueue = lume::SpscRingQueue<int>;
  static_assert(noexcept(std::declval<IntQueue&>().TryPush(std::declval<const int&>())));
  static_assert(noexcept(std::declval<IntQueue&>().TryPush(std::declval<int&&>())));
  static_assert(noexcept(std::declval<IntQueue&>().TryEmplace(3)));
  static_assert(noexcept(std::declval<IntQueue&>().TryPop(std::declval<int&>())));

  using WordQueue = lume::SpscRingQueue<std::uint64_t>;
  static_assert(noexcept(std::declval<WordQueue&>().TryPush(std::declval<const std::uint64_t&>())));
  static_assert(noexcept(std::declval<WordQueue&>().TryPush(std::declval<std::uint64_t&&>())));
  static_assert(noexcept(std::declval<WordQueue&>().TryEmplace(std::uint64_t{3})));
  static_assert(noexcept(std::declval<WordQueue&>().TryPop(std::declval<std::uint64_t&>())));

  using ThrowingQueue = lume::SpscRingQueue<ThrowingValue>;
  static_assert(
      !noexcept(std::declval<ThrowingQueue&>().TryPush(std::declval<const ThrowingValue&>())));
  static_assert(!noexcept(std::declval<ThrowingQueue&>().TryPush(std::declval<ThrowingValue&&>())));
  static_assert(!noexcept(std::declval<ThrowingQueue&>().TryEmplace(2)));
  static_assert(!noexcept(std::declval<ThrowingQueue&>().TryPop(std::declval<ThrowingValue&>())));
  static_assert(!std::is_nothrow_copy_constructible_v<ThrowingValue>);
  static_assert(!std::is_nothrow_move_constructible_v<ThrowingValue>);
  static_assert(!std::is_nothrow_move_assignable_v<ThrowingValue>);

  using CopyOnlyQueue = lume::SpscRingQueue<ThrowingCopyOnly>;
  static_assert(
      !noexcept(std::declval<CopyOnlyQueue&>().TryPush(std::declval<const ThrowingCopyOnly&>())));
  static_assert(
      noexcept(std::declval<CopyOnlyQueue&>().TryPush(std::declval<ThrowingCopyOnly&&>())));
  static_assert(noexcept(std::declval<CopyOnlyQueue&>().TryEmplace(3)));
  static_assert(noexcept(std::declval<CopyOnlyQueue&>().TryPop(std::declval<ThrowingCopyOnly&>())));
}

LUME_TEST(throwing_copy_push_propagates_and_leaves_queue_unchanged) {
  ThrowingValue::Reset();
  {
    lume::SpscRingQueue<ThrowingValue> queue(4);
    const ThrowingValue seed(1);
    LUME_CHECK(queue.TryPush(seed));
    const ThrowingValue source(2);
    ThrowingValue::throw_on_copy = true;
    LUME_CHECK(Throws([&queue, &source] { (void)queue.TryPush(source); }));
    ThrowingValue::throw_on_copy = false;
    LUME_CHECK_EQ(ThrowingValue::live, 3);
    LUME_CHECK_EQ(queue.Full(), false);

    // The queued element survives, and a later copy push works in FIFO order.
    LUME_CHECK(queue.TryPush(source));
    ThrowingValue out(0);
    LUME_CHECK(queue.TryPop(out));
    LUME_CHECK_EQ(out.Value(), 1);
    LUME_CHECK(queue.TryPop(out));
    LUME_CHECK_EQ(out.Value(), 2);
    LUME_CHECK(queue.Empty());
  }
  LUME_CHECK_EQ(ThrowingValue::live, 0);
}

LUME_TEST(throwing_move_push_propagates_and_leaves_queue_unchanged) {
  ThrowingValue::Reset();
  {
    lume::SpscRingQueue<ThrowingValue> queue(4);
    ThrowingValue value(5);
    ThrowingValue::throw_on_move = true;
    LUME_CHECK(Throws([&queue, &value] { (void)queue.TryPush(std::move(value)); }));
    ThrowingValue::throw_on_move = false;
    LUME_CHECK(queue.Empty());
    LUME_CHECK_EQ(ThrowingValue::live, 1);

    LUME_CHECK(queue.TryPush(std::move(value)));
    LUME_CHECK_EQ(ThrowingValue::live, 2);
    ThrowingValue out(0);
    LUME_CHECK(queue.TryPop(out));
    LUME_CHECK_EQ(out.Value(), 5);
    LUME_CHECK(queue.Empty());
  }
  LUME_CHECK_EQ(ThrowingValue::live, 0);
}

LUME_TEST(throwing_emplace_propagates_and_leaves_queue_unchanged) {
  ThrowingValue::Reset();
  {
    lume::SpscRingQueue<ThrowingValue> queue(2);
    ThrowingValue::throw_on_int = true;
    LUME_CHECK(Throws([&queue] { (void)queue.TryEmplace(7); }));
    ThrowingValue::throw_on_int = false;
    LUME_CHECK(queue.Empty());
    LUME_CHECK_EQ(ThrowingValue::live, 0);

    LUME_CHECK(queue.TryEmplace(8));
    ThrowingValue out(0);
    LUME_CHECK(queue.TryPop(out));
    LUME_CHECK_EQ(out.Value(), 8);
  }
  LUME_CHECK_EQ(ThrowingValue::live, 0);
}

LUME_TEST(full_queue_does_not_construct_on_failed_push) {
  ThrowingValue::Reset();
  {
    lume::SpscRingQueue<ThrowingValue> queue(2);
    LUME_CHECK(queue.TryEmplace(1));
    LUME_CHECK(queue.TryEmplace(2));
    LUME_CHECK(queue.Full());

    ThrowingValue source(3);
    ThrowingValue::throw_on_copy = true;
    ThrowingValue::throw_on_move = true;
    ThrowingValue::throw_on_assign = true;
    LUME_CHECK(!queue.TryPush(source));
    LUME_CHECK(!queue.TryPush(std::move(source)));
    LUME_CHECK(!queue.TryEmplace(4));
    LUME_CHECK_EQ(ThrowingValue::copies, 0);
    LUME_CHECK_EQ(ThrowingValue::moves, 0);

    ThrowingValue::throw_on_copy = false;
    ThrowingValue::throw_on_move = false;
    ThrowingValue::throw_on_assign = false;
    ThrowingValue out(0);
    LUME_CHECK(queue.TryPop(out));
    LUME_CHECK_EQ(out.Value(), 1);
    LUME_CHECK(queue.TryPop(out));
    LUME_CHECK_EQ(out.Value(), 2);
  }
  LUME_CHECK_EQ(ThrowingValue::live, 0);
}

LUME_TEST(throwing_pop_assignment_propagates_and_keeps_element_queued) {
  ThrowingValue::Reset();
  {
    lume::SpscRingQueue<ThrowingValue> queue(4);
    LUME_CHECK(queue.TryEmplace(1));
    LUME_CHECK(queue.TryEmplace(2));
    ThrowingValue out(9);

    ThrowingValue::throw_on_assign = true;
    LUME_CHECK(Throws([&queue, &out] { (void)queue.TryPop(out); }));
    ThrowingValue::throw_on_assign = false;

    // The failed pop neither destroys nor drops the front element.
    LUME_CHECK_EQ(ThrowingValue::live, 3);
    LUME_CHECK_EQ(queue.Full(), false);
    LUME_CHECK(!queue.Empty());
    LUME_CHECK(queue.TryPop(out));
    LUME_CHECK_EQ(out.Value(), 1);
    LUME_CHECK(queue.TryPop(out));
    LUME_CHECK_EQ(out.Value(), 2);
    LUME_CHECK(queue.Empty());
  }
  LUME_CHECK_EQ(ThrowingValue::live, 0);
}

LUME_TEST(throwing_copy_only_rejects_copy_but_moves_cleanly) {
  lume::SpscRingQueue<ThrowingCopyOnly> queue(4);
  const ThrowingCopyOnly input(1);
  LUME_CHECK(Throws([&queue, &input] { (void)queue.TryPush(input); }));
  LUME_CHECK(queue.Empty());

  LUME_CHECK(queue.TryPush(ThrowingCopyOnly{2}));
  LUME_CHECK(queue.TryEmplace(3));
  ThrowingCopyOnly out(0);
  LUME_CHECK(queue.TryPop(out));
  LUME_CHECK_EQ(out.Value(), 2);
  LUME_CHECK(queue.TryPop(out));
  LUME_CHECK_EQ(out.Value(), 3);
  LUME_CHECK(queue.Empty());
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
