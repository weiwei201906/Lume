import std;
import lume;

namespace {

constexpr std::uint64_t kItemCount = 1'000'000;

}  // namespace

auto main() -> int {
  lume::SpscRingQueue<std::uint64_t, 1024> queue;
  std::atomic<bool> producer_done{false};
  std::uint64_t consumed = 0;

  std::thread producer([&queue, &producer_done] {
    for (std::uint64_t value = 0; value < kItemCount; ++value) {
      while (!queue.TryPush(value)) {
        std::this_thread::yield();
      }
    }
    producer_done.store(true);
  });

  std::thread consumer([&queue, &producer_done, &consumed] {
    std::uint64_t expected = 0;
    while (expected < kItemCount) {
      std::uint64_t value = 0;
      if (!queue.TryPop(value)) {
        if (producer_done.load() && queue.Empty()) {
          break;
        }
        std::this_thread::yield();
        continue;
      }
      if (value != expected) {
        consumed = value + kItemCount;
        return;
      }
      ++expected;
      ++consumed;
    }
  });

  producer.join();
  consumer.join();

  if (consumed != kItemCount) {
    std::println("queue stress failed at {}", consumed);
    return 1;
  }

  std::println("test_ring_queue_stress: ok");
  return 0;
}
