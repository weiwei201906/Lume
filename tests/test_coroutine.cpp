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

// These awaiters park the coroutine through the scheduler's public waiter
// registration APIs and record its promise so a test can call Resume directly
// in a state the scheduler must refuse.
// The await_* hook names are required by the C++ coroutine protocol, so the
// project's CamelCase function naming rule does not apply to them.
// NOLINTBEGIN(readability-identifier-naming)
struct CaptureFrame {
  lume::PromiseBase** slot = nullptr;
  lume::Task<void>::Handle* handle_slot = nullptr;
  bool register_twice = false;

  [[nodiscard]] auto await_ready() const noexcept -> bool {
    return false;
  }

  template <typename Promise>
  void await_suspend(std::coroutine_handle<Promise> handle) const noexcept {
    *slot = &handle.promise();
    if (handle_slot != nullptr) {
      *handle_slot = handle;
    }
    // NOLINTNEXTLINE(misc-const-correctness): registration mutates the scheduler.
    lume::CoroutineScheduler* scheduler = lume::CoroutineScheduler::Current();
    scheduler->AddFrameWaiter(handle);
    if (register_twice) {
      scheduler->AddFrameWaiter(handle);
    }
  }

  void await_resume() const noexcept {}
};

struct CaptureTimer {
  lume::PromiseBase** slot = nullptr;
  std::chrono::nanoseconds delay;
  lume::Task<void>::Handle* handle_slot = nullptr;
  bool register_twice = false;

  [[nodiscard]] auto await_ready() const noexcept -> bool {
    return false;
  }

  template <typename Promise>
  void await_suspend(std::coroutine_handle<Promise> handle) const noexcept {
    *slot = &handle.promise();
    if (handle_slot != nullptr) {
      *handle_slot = handle;
    }
    // NOLINTNEXTLINE(misc-const-correctness): registration mutates the scheduler.
    lume::CoroutineScheduler* scheduler = lume::CoroutineScheduler::Current();
    scheduler->AddTimer(handle, delay);
    if (register_twice) {
      scheduler->AddTimer(handle, delay);
    }
  }

  void await_resume() const noexcept {}
};

struct CaptureExternal {
  lume::PromiseBase** slot = nullptr;
  lume::Task<void>::Handle* handle_slot = nullptr;
  bool register_twice = false;

  [[nodiscard]] auto await_ready() const noexcept -> bool {
    return false;
  }

  template <typename Promise>
  void await_suspend(std::coroutine_handle<Promise> handle) const noexcept {
    *slot = &handle.promise();
    if (handle_slot != nullptr) {
      *handle_slot = handle;
    }
    // NOLINTNEXTLINE(misc-const-correctness): registration mutates the scheduler.
    lume::CoroutineScheduler* scheduler = lume::CoroutineScheduler::Current();
    scheduler->AddExternalWaiter(handle, nullptr, nullptr);
    if (register_twice) {
      scheduler->AddExternalWaiter(handle, nullptr, nullptr);
    }
  }

  void await_resume() const noexcept {}
};

// Parks without registering a scheduler wait list. A scheduled root already has
// its scheduler node handle and owner set, so a direct Resume is a valid wake-up.
struct CaptureUnregistered {
  lume::PromiseBase** slot = nullptr;

  [[nodiscard]] auto await_ready() const noexcept -> bool {
    return false;
  }

  template <typename Promise>
  void await_suspend(std::coroutine_handle<Promise> handle) const noexcept {
    *slot = &handle.promise();
  }

  void await_resume() const noexcept {}
};

// NOLINTEND(readability-identifier-naming)

auto ParkOnFrame(lume::PromiseBase** slot, int* runs) -> lume::Task<void> {
  co_await CaptureFrame{slot};
  ++*runs;
}

auto ParkOnTimer(lume::PromiseBase** slot, int* runs, std::chrono::nanoseconds delay)
    -> lume::Task<void> {
  co_await CaptureTimer{slot, delay};
  ++*runs;
}

auto ParkOnExternal(lume::PromiseBase** slot, int* runs) -> lume::Task<void> {
  co_await CaptureExternal{slot};
  ++*runs;
}

auto ParkUnregistered(lume::PromiseBase** slot, int* runs) -> lume::Task<void> {
  co_await CaptureUnregistered{slot};
  ++*runs;
}

// Variants that also expose the typed handle so a test can attempt a
// registration on a node that is already parked or queued.
auto ParkOnFrameHandle(lume::PromiseBase** slot, lume::Task<void>::Handle* handle_slot, int* runs)
    -> lume::Task<void> {
  co_await CaptureFrame{slot, handle_slot};
  ++*runs;
}

auto ParkOnTimerHandle(lume::PromiseBase** slot, lume::Task<void>::Handle* handle_slot, int* runs,
                       std::chrono::nanoseconds delay) -> lume::Task<void> {
  co_await CaptureTimer{slot, delay, handle_slot};
  ++*runs;
}

auto ParkOnExternalHandle(lume::PromiseBase** slot, lume::Task<void>::Handle* handle_slot,
                          int* runs) -> lume::Task<void> {
  co_await CaptureExternal{slot, handle_slot};
  ++*runs;
}

// Register the same node twice in one await_suspend; the second registration
// must be refused and leave the first one intact.
auto ParkOnFrameTwice(lume::PromiseBase** slot, int* runs) -> lume::Task<void> {
  co_await CaptureFrame{slot, nullptr, true};
  ++*runs;
}

auto ParkOnTimerTwice(lume::PromiseBase** slot, int* runs, std::chrono::nanoseconds delay)
    -> lume::Task<void> {
  co_await CaptureTimer{slot, delay, nullptr, true};
  ++*runs;
}

auto ParkOnExternalTwice(lume::PromiseBase** slot, int* runs) -> lume::Task<void> {
  co_await CaptureExternal{slot, nullptr, true};
  ++*runs;
}

auto ResumeFromOtherScheduler(lume::CoroutineScheduler* target, lume::PromiseBase* promise)
    -> lume::Task<void> {
  target->Resume(*promise);
  co_return;
}

// Resuming a frame waiter is the wrong wake-up path: it is refused and counted,
// and BeginFrame still wakes the coroutine at the next frame.
auto TestResumeFrameViolation() -> bool {
  lume::CoroutineScheduler scheduler;
  lume::PromiseBase* parked = nullptr;
  int runs = 0;
  scheduler.Schedule(ParkOnFrame(&parked, &runs));
  scheduler.RunReady(64);
  if (parked == nullptr || runs != 0) {
    return false;
  }
  scheduler.Resume(*parked);
  if (scheduler.ResumeViolations() != 1 || runs != 0) {
    return false;
  }
  scheduler.BeginFrame(0ns);
  scheduler.RunReady(64);
  return runs == 1 && scheduler.ResumeViolations() == 1;
}

// Resuming a timer waiter before its deadline is refused and counted; the node
// stays in the timer heap and wakes at the first BeginFrame at or after the
// deadline.
auto TestResumeTimerViolation() -> bool {
  lume::CoroutineScheduler scheduler;
  lume::PromiseBase* parked = nullptr;
  int runs = 0;
  scheduler.Schedule(ParkOnTimer(&parked, &runs, 16ms));
  scheduler.BeginFrame(0ns);
  scheduler.RunReady(64);
  if (parked == nullptr || runs != 0) {
    return false;
  }
  scheduler.Resume(*parked);
  if (scheduler.ResumeViolations() != 1 || runs != 0) {
    return false;
  }
  scheduler.BeginFrame(8ms);
  scheduler.RunReady(64);
  if (runs != 0 || scheduler.ResumeViolations() != 1) {
    return false;
  }
  scheduler.BeginFrame(15ms);
  scheduler.RunReady(64);
  if (runs != 0 || scheduler.ResumeViolations() != 1) {
    return false;
  }
  scheduler.BeginFrame(16ms);
  scheduler.RunReady(64);
  return runs == 1 && scheduler.ResumeViolations() == 1;
}

// A valid external wake-up unlinks the waiter and queues it once. A second
// Resume while the node is already queued coalesces without counting.
auto TestResumeExternal() -> bool {
  lume::CoroutineScheduler scheduler;
  lume::PromiseBase* parked = nullptr;
  int runs = 0;
  scheduler.Schedule(ParkOnExternal(&parked, &runs));
  scheduler.RunReady(64);
  if (parked == nullptr || runs != 0) {
    return false;
  }
  scheduler.Resume(*parked);
  scheduler.Resume(*parked);
  if (scheduler.ResumeViolations() != 0 || runs != 0) {
    return false;
  }
  scheduler.RunReady(64);
  return runs == 1 && scheduler.ResumeViolations() == 0;
}

// A scheduled root parked by an unregistered awaitable keeps the handle and
// owner set by Schedule, so a direct Resume from kNone is still valid.
auto TestResumeUnregistered() -> bool {
  lume::CoroutineScheduler scheduler;
  lume::PromiseBase* parked = nullptr;
  int runs = 0;
  scheduler.Schedule(ParkUnregistered(&parked, &runs));
  scheduler.RunReady(64);
  if (parked == nullptr || runs != 0 || scheduler.ResumeViolations() != 0) {
    return false;
  }
  scheduler.Resume(*parked);
  scheduler.Resume(*parked);
  if (scheduler.ResumeViolations() != 0) {
    return false;
  }
  scheduler.RunReady(64);
  return runs == 1 && scheduler.ResumeViolations() == 0;
}

// A promise with no handle or owner cannot be woken; Resume counts it and
// queues nothing instead of enqueueing a null handle.
auto TestResumeEmptyPromise() -> bool {
  lume::CoroutineScheduler scheduler;
  lume::PromiseBase empty;
  scheduler.Resume(empty);
  if (scheduler.ResumeViolations() != 1) {
    return false;
  }
  return scheduler.RunReady(64) == 0 && scheduler.ResumeViolations() == 1;
}

// Resuming a waiter from inside a different scheduler's RunReady is refused and
// counted. The same call from outside RunReady is a valid wake-up.
auto TestResumeFromOtherScheduler() -> bool {
  lume::CoroutineScheduler target;
  lume::CoroutineScheduler caller;
  lume::PromiseBase* parked = nullptr;
  int runs = 0;
  target.Schedule(ParkOnExternal(&parked, &runs));
  target.RunReady(64);
  if (parked == nullptr || runs != 0) {
    return false;
  }
  caller.Schedule(ResumeFromOtherScheduler(&target, parked));
  caller.RunReady(64);
  if (target.ResumeViolations() != 1 || runs != 0) {
    return false;
  }
  target.Resume(*parked);
  target.RunReady(64);
  return runs == 1 && target.ResumeViolations() == 1;
}

// Adding the same node to the frame-waiter list twice used to create a
// self-loop: BeginFrame then walked the node forever and queued it twice. The
// second registration is refused and counted, the first stays intact, and the
// coroutine is resumed exactly once at the next frame.
auto TestDoubleFrameRegistrationRefused() -> bool {
  lume::CoroutineScheduler scheduler;
  // NOLINTNEXTLINE(misc-const-correctness): the capture writes through PromiseBase**.
  lume::PromiseBase* parked = nullptr;
  int runs = 0;
  scheduler.Schedule(ParkOnFrameTwice(&parked, &runs));
  scheduler.RunReady(64);
  if (parked == nullptr || runs != 0 || scheduler.WaiterViolations() != 1 ||
      scheduler.ResumeViolations() != 0) {
    return false;
  }
  scheduler.BeginFrame(0ns);
  scheduler.RunReady(64);
  if (runs != 1 || scheduler.WaiterViolations() != 1) {
    return false;
  }
  scheduler.BeginFrame(16ms);
  return scheduler.RunReady(64) == 0 && runs == 1 && scheduler.WaiterViolations() == 1;
}

// Adding the same node to the timer heap twice used to wake one promise twice
// and corrupt the heap. The duplicate is refused; the original timer still
// fires at its deadline only.
auto TestDoubleTimerRegistrationRefused() -> bool {
  lume::CoroutineScheduler scheduler;
  // NOLINTNEXTLINE(misc-const-correctness): the capture writes through PromiseBase**.
  lume::PromiseBase* parked = nullptr;
  int runs = 0;
  scheduler.Schedule(ParkOnTimerTwice(&parked, &runs, 16ms));
  scheduler.BeginFrame(0ns);
  scheduler.RunReady(64);
  if (parked == nullptr || runs != 0 || scheduler.WaiterViolations() != 1) {
    return false;
  }
  scheduler.BeginFrame(8ms);
  scheduler.RunReady(64);
  if (runs != 0 || scheduler.WaiterViolations() != 1) {
    return false;
  }
  scheduler.BeginFrame(16ms);
  scheduler.RunReady(64);
  if (runs != 1 || scheduler.WaiterViolations() != 1) {
    return false;
  }
  // The duplicate heap entry is gone too, so no later frame wakes the
  // already-destroyed coroutine.
  scheduler.BeginFrame(100ms);
  return scheduler.RunReady(64) == 0 && runs == 1 && scheduler.WaiterViolations() == 1;
}

// Adding the same node to the external-waiter list twice used to make the
// external links point at the node itself, so a later Resume or teardown would
// walk a cycle. The duplicate is refused; the single registration still resumes
// once through Resume.
auto TestDoubleExternalRegistrationRefused() -> bool {
  lume::CoroutineScheduler scheduler;
  lume::PromiseBase* parked = nullptr;
  int runs = 0;
  scheduler.Schedule(ParkOnExternalTwice(&parked, &runs));
  scheduler.RunReady(64);
  if (parked == nullptr || runs != 0 || scheduler.WaiterViolations() != 1) {
    return false;
  }
  // External waiters are not moved by BeginFrame.
  scheduler.BeginFrame(0ns);
  scheduler.RunReady(64);
  if (runs != 0 || scheduler.WaiterViolations() != 1) {
    return false;
  }
  scheduler.Resume(*parked);
  scheduler.RunReady(64);
  return runs == 1 && scheduler.WaiterViolations() == 1 && scheduler.ResumeViolations() == 0;
}

// A node parked on a frame refuses timer, external, and frame registration.
// The frame registration remains the only one, so BeginFrame resumes the
// coroutine once and the refused timer never fires later.
auto TestFrameNodeRejectsOtherRegistrations() -> bool {
  lume::CoroutineScheduler scheduler;
  // NOLINTNEXTLINE(misc-const-correctness): the capture writes through PromiseBase**.
  lume::PromiseBase* parked = nullptr;
  lume::Task<void>::Handle handle{};
  int runs = 0;
  scheduler.Schedule(ParkOnFrameHandle(&parked, &handle, &runs));
  scheduler.RunReady(64);
  if (parked == nullptr || handle == nullptr || runs != 0) {
    return false;
  }
  scheduler.AddTimer(handle, 16ms);
  scheduler.AddExternalWaiter(handle, nullptr, nullptr);
  scheduler.AddFrameWaiter(handle);
  if (scheduler.WaiterViolations() != 3 || runs != 0) {
    return false;
  }
  scheduler.BeginFrame(0ns);
  scheduler.RunReady(64);
  if (runs != 1 || scheduler.WaiterViolations() != 3) {
    return false;
  }
  scheduler.BeginFrame(100ms);
  return scheduler.RunReady(64) == 0 && runs == 1 && scheduler.WaiterViolations() == 3;
}

// A node parked on a timer refuses frame, external, and duplicate timer
// registration. The original deadline is unchanged (a duplicate with an
// earlier delay would otherwise fire first), and the coroutine wakes once.
auto TestTimerNodeRejectsOtherRegistrations() -> bool {
  lume::CoroutineScheduler scheduler;
  // NOLINTNEXTLINE(misc-const-correctness): the capture writes through PromiseBase**.
  lume::PromiseBase* parked = nullptr;
  lume::Task<void>::Handle handle{};
  int runs = 0;
  scheduler.Schedule(ParkOnTimerHandle(&parked, &handle, &runs, 16ms));
  scheduler.BeginFrame(0ns);
  scheduler.RunReady(64);
  if (parked == nullptr || handle == nullptr || runs != 0) {
    return false;
  }
  scheduler.AddFrameWaiter(handle);
  scheduler.AddExternalWaiter(handle, nullptr, nullptr);
  scheduler.AddTimer(handle, 4ms);
  if (scheduler.WaiterViolations() != 3 || runs != 0) {
    return false;
  }
  scheduler.BeginFrame(8ms);
  scheduler.RunReady(64);
  if (runs != 0 || scheduler.WaiterViolations() != 3) {
    return false;
  }
  scheduler.BeginFrame(15ms);
  scheduler.RunReady(64);
  if (runs != 0) {
    return false;
  }
  scheduler.BeginFrame(16ms);
  scheduler.RunReady(64);
  if (runs != 1 || scheduler.WaiterViolations() != 3) {
    return false;
  }
  scheduler.BeginFrame(100ms);
  return scheduler.RunReady(64) == 0 && runs == 1;
}

// A node parked as an external waiter refuses frame, timer, and duplicate
// external registration. Only the original Resume wakes it, and no later
// BeginFrame can move it.
auto TestExternalNodeRejectsOtherRegistrations() -> bool {
  lume::CoroutineScheduler scheduler;
  lume::PromiseBase* parked = nullptr;
  lume::Task<void>::Handle handle{};
  int runs = 0;
  scheduler.Schedule(ParkOnExternalHandle(&parked, &handle, &runs));
  scheduler.RunReady(64);
  if (parked == nullptr || handle == nullptr || runs != 0) {
    return false;
  }
  scheduler.AddFrameWaiter(handle);
  scheduler.AddTimer(handle, 16ms);
  scheduler.AddExternalWaiter(handle, nullptr, nullptr);
  if (scheduler.WaiterViolations() != 3 || runs != 0) {
    return false;
  }
  scheduler.BeginFrame(100ms);
  scheduler.RunReady(64);
  if (runs != 0 || scheduler.WaiterViolations() != 3) {
    return false;
  }
  scheduler.Resume(*parked);
  scheduler.RunReady(64);
  if (runs != 1 || scheduler.WaiterViolations() != 3) {
    return false;
  }
  scheduler.BeginFrame(200ms);
  return scheduler.RunReady(64) == 0 && runs == 1;
}

// A node that is already queued ready refuses every waiter registration. The
// ready wake-up is preserved: RunReady still resumes it once and only once.
auto TestReadyNodeRejectsRegistrations() -> bool {
  lume::CoroutineScheduler scheduler;
  lume::PromiseBase* parked = nullptr;
  lume::Task<void>::Handle handle{};
  int runs = 0;
  scheduler.Schedule(ParkOnExternalHandle(&parked, &handle, &runs));
  scheduler.RunReady(64);
  if (parked == nullptr || handle == nullptr) {
    return false;
  }
  scheduler.Resume(*parked);
  scheduler.AddFrameWaiter(handle);
  scheduler.AddTimer(handle, 16ms);
  scheduler.AddExternalWaiter(handle, nullptr, nullptr);
  if (scheduler.WaiterViolations() != 3 || runs != 0) {
    return false;
  }
  scheduler.BeginFrame(0ns);
  scheduler.RunReady(64);
  if (runs != 1 || scheduler.WaiterViolations() != 3) {
    return false;
  }
  scheduler.BeginFrame(100ms);
  return scheduler.RunReady(64) == 0 && runs == 1;
}

// A null coroutine handle has no promise to link. Every registration entry
// point refuses it and counts instead of dereferencing it.
auto TestNullHandleRegistrationRefused() -> bool {
  lume::CoroutineScheduler scheduler;
  const lume::Task<void>::Handle empty{};
  scheduler.AddFrameWaiter(empty);
  scheduler.AddTimer(empty, 16ms);
  scheduler.AddExternalWaiter(empty, nullptr, nullptr);
  if (scheduler.WaiterViolations() != 3 || scheduler.ResumeViolations() != 0) {
    return false;
  }
  scheduler.BeginFrame(16ms);
  return scheduler.RunReady(64) == 0 && scheduler.WaiterViolations() == 3;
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

  // The legacy flows above never misuse the scheduler; both counters stay zero.
  if (scheduler.ResumeViolations() != 0 || scheduler.WaiterViolations() != 0) {
    return 1;
  }

  if (!TestResumeFrameViolation() || !TestResumeTimerViolation() || !TestResumeExternal() ||
      !TestResumeUnregistered() || !TestResumeEmptyPromise() || !TestResumeFromOtherScheduler() ||
      !TestDoubleFrameRegistrationRefused() || !TestDoubleTimerRegistrationRefused() ||
      !TestDoubleExternalRegistrationRefused() || !TestFrameNodeRejectsOtherRegistrations() ||
      !TestTimerNodeRejectsOtherRegistrations() || !TestExternalNodeRejectsOtherRegistrations() ||
      !TestReadyNodeRejectsRegistrations() || !TestNullHandleRegistrationRefused()) {
    return 1;
  }

  std::println("test_coroutine: ok");
  return 0;
}
