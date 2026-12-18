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

// A nested task that suspends on a frame: the child is woken by the scheduler
// while its detached root is suspended on the parent's Task::Awaiter. The
// scheduler must destroy the root when the chain completes without touching the
// child handle after the parent's Awaiter has released it.
auto InnerFrame(int* frames) -> lume::Task<void> {
  co_await lume::NextFrame();
  ++*frames;
}

auto OuterFrame(int* frames) -> lume::Task<void> {
  co_await InnerFrame(frames);
}

// The same nested shape for a timer wake-up: the child is parked in the timer
// heap while the detached root is suspended on the parent's Task::Awaiter.
auto InnerSleep(int* woke) -> lume::Task<void> {
  co_await lume::Sleep(16ms);
  ++*woke;
}

auto OuterSleep(int* woke) -> lume::Task<void> {
  co_await InnerSleep(woke);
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

  int frames = 0;  // NOLINT(misc-const-correctness): incremented by the coroutine
  scheduler.Schedule(CountFrames(&frames));
  for (int index = 0; index < 5; ++index) {
    scheduler.BeginFrame(std::chrono::nanoseconds{index * 16'000'000});
    scheduler.RunReady(64);
  }
  if (frames != 3) {
    return 1;
  }

  int woke = 0;  // NOLINT(misc-const-correctness): incremented by the coroutine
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

  // A detached root awaits a child that itself awaits a frame. The frame waiter
  // is the non-detached child; completing the chain must not leave the root or
  // the child behind.
  int nested_frames = 0;
  scheduler.Schedule(OuterFrame(&nested_frames));
  scheduler.BeginFrame(210ms);
  scheduler.RunReady(64);
  if (nested_frames != 0) {
    return 1;
  }
  scheduler.BeginFrame(220ms);
  scheduler.RunReady(64);
  if (nested_frames != 1) {
    return 1;
  }

  int nested_woke = 0;
  scheduler.Schedule(OuterSleep(&nested_woke));
  scheduler.BeginFrame(230ms);
  scheduler.RunReady(64);
  scheduler.BeginFrame(240ms);
  scheduler.RunReady(64);
  if (nested_woke != 0) {
    return 1;
  }
  scheduler.BeginFrame(250ms);
  scheduler.RunReady(64);
  if (nested_woke != 1) {
    return 1;
  }

  std::println("test_coroutine: ok");
  return 0;
}
