import std;
import lume;

namespace {

constexpr std::size_t kTestCapacity = 8;

class NonDefault {
 public:
  explicit NonDefault(int value) : value_(value) {}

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

}  // namespace

auto main() -> int {
  if (!TestFifo() || !TestWraparound() || !TestNonDefault()) {
    return 1;
  }
  std::println("test_ring_queue: ok");
  return 0;
}
