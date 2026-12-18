import std;
import lume;

namespace {

auto ValueTask(int value) -> lume::Task<int> {
  co_return value;
}

auto VoidTask() -> lume::Task<void> {
  co_return;
}

// Transfers a frame out of a task or awaiter and leaves the source moved-from.
// The helper makes the intentional moved-from state explicit at the call site.
template <typename T>
auto MoveOut(T& value) -> T {
  return std::move(value);
}

// Exercises default-constructed and moved-from tasks/awaiters. A task with no
// frame must complete immediately with a deterministic default value instead of
// dereferencing a null coroutine handle.
auto AwaitDefaults(int* from_default, int* from_moved_task, int* from_value, bool* void_ok)
    -> lume::Task<void> {
  lume::Task<int> empty;
  *from_default = co_await std::move(empty);

  lume::Task<int> live = ValueTask(42);
  [[maybe_unused]] const lume::Task<int> owner = MoveOut(live);
  // `live` is moved-from; awaiting it must not touch the frame `owner` retains.
  *from_moved_task = co_await std::move(live);

  lume::Task<int> valued = ValueTask(5);
  *from_value = co_await std::move(valued);

  lume::Task<void> empty_void;
  co_await std::move(empty_void);

  lume::Task<void> live_void = VoidTask();
  [[maybe_unused]] const lume::Task<void> void_owner = MoveOut(live_void);
  co_await std::move(live_void);
  *void_ok = true;
}

}  // namespace

auto main() -> int {
  // A default Awaiter has a null handle: await_ready is true and await_resume
  // returns a value-initialized T.
  lume::Task<int>::Awaiter empty_awaiter{lume::Task<int>::Handle{}};
  if (!empty_awaiter.await_ready() || empty_awaiter.await_resume() != 0) {
    return 1;
  }

  // Moving an Awaiter transfers the frame to the destination and leaves the
  // source with a null handle. Resuming the moved-from source returns T{}; the
  // destination still owns the (never started) frame and releases it on scope
  // exit.
  lume::Task<int>::Awaiter source = std::move(ValueTask(9)).operator co_await();
  const lume::Task<int>::Awaiter owner = MoveOut(source);
  if (!source.await_ready() || source.await_resume() != 0) {
    return 1;
  }
  if (owner.await_ready()) {
    return 1;
  }

  int from_default = -1;
  int from_moved_task = -1;
  int from_value = -1;
  bool void_ok = false;
  lume::CoroutineScheduler scheduler;
  scheduler.Schedule(AwaitDefaults(&from_default, &from_moved_task, &from_value, &void_ok));
  scheduler.BeginFrame(std::chrono::nanoseconds{0});
  scheduler.RunReady(64);
  if (from_default != 0 || from_moved_task != 0 || from_value != 5 || !void_ok) {
    return 1;
  }

  std::println("test_task: ok");
  return 0;
}
