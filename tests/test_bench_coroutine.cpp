import std;
import lume;

namespace {

constexpr std::size_t kTasks = 100'000;

auto Noop() -> lume::Task<void> {
  co_return;
}

}  // namespace

auto main() -> int {
  lume::CoroutineScheduler scheduler;
  const auto start = std::chrono::steady_clock::now();
  for (std::size_t i = 0; i < kTasks; ++i) {
    scheduler.Schedule(Noop());
  }
  scheduler.BeginFrame(std::chrono::nanoseconds{0});
  const std::size_t resumed = scheduler.RunReady(kTasks);
  const auto elapsed = std::chrono::steady_clock::now() - start;
  const auto nanoseconds = std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();

  if (resumed != kTasks) {
    return 1;
  }
  if (nanoseconds > 10'000'000'000LL) {
    return 1;
  }

  std::println("test_bench_coroutine: {} ns/task", static_cast<double>(nanoseconds) / kTasks);
  return 0;
}
