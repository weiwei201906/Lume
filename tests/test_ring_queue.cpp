import std;
import lume;

namespace {

constexpr std::size_t kTestCapacity = 8;

auto TestFifo() -> bool {
  lume::SpscRingQueue<int, kTestCapacity> queue;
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
  lume::SpscRingQueue<int, kTestCapacity> queue;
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
  if (!TestFifo() || !TestWraparound()) {
    return 1;
  }
  std::println("test_ring_queue: ok");
  return 0;
}
