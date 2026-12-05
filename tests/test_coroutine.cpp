import std;
import lume;

namespace {

using namespace std::chrono_literals;

auto Inner() -> lume::Task<int> {
  co_return 7;
}

auto Outer(int* result) -> lume::Task<void> {
  const int value = co_await Inner();
  *result = value + 1;
}

auto CountFrames(int* frames) -> lume::Task<void> {
  for (int index = 0; index < 3; ++index) {
    co_await lume::NextFrame();
    ++*frames;
  }
}

auto SleepOnce(int* woke) -> lume::Task<void> {
  co_await lume::Sleep(16ms);
  *woke = 1;
}

auto Child(int* runs) -> lume::Task<void> {
  ++*runs;
  co_return;
}

auto Parent(lume::CoroutineScheduler* scheduler, int* runs) -> lume::Task<void> {
  scheduler->Schedule(Child(runs));
  co_return;
}

}  // namespace

auto main() -> int {
  lume::CoroutineScheduler scheduler;

  int nested_result = 0;
  scheduler.Schedule(Outer(&nested_result));
  scheduler.BeginFrame(0ns);
  scheduler.RunReady(64);
  if (nested_result != 8) {
    return 1;
  }

  int frames = 0;  // NOLINT(misc-const-correctness)
  scheduler.Schedule(CountFrames(&frames));
  for (int index = 0; index < 5; ++index) {
    scheduler.BeginFrame(std::chrono::nanoseconds{index * 16'000'000});
    scheduler.RunReady(64);
  }
  if (frames != 3) {
    return 1;
  }

  int woke = 0;  // NOLINT(misc-const-correctness)
  scheduler.Schedule(SleepOnce(&woke));
  scheduler.BeginFrame(100ms);
  scheduler.RunReady(64);
  if (woke != 0) {
    return 1;
  }
  scheduler.BeginFrame(110ms);
  scheduler.RunReady(64);
  if (woke != 0) {
    return 1;
  }
  scheduler.BeginFrame(200ms);
  scheduler.RunReady(64);
  if (woke != 1) {
    return 1;
  }

  int nested_runs = 0;
  scheduler.Schedule(Parent(&scheduler, &nested_runs));
  scheduler.BeginFrame(200ms);
  scheduler.RunReady(64);
  if (nested_runs != 1) {
    return 1;
  }

  std::println("test_coroutine: ok");
  return 0;
}

