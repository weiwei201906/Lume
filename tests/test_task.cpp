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
// dereferencing a null coroutine handle. A moved-from task still uses that
// fallback, and also counts an await violation.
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

struct AwaitViolationResults {
  int default_first = -1;
  int default_second = -1;
  int moved_value = -1;
  int owned_value = -1;
  int moved_again_value = -1;
  int consumed_first = -1;
  int consumed_second = -1;
  int released_value = -1;
};

// Every invalid await falls back to a defined value (T{} for a value task,
// immediate completion for Task<void>) and increments AwaitViolations(). The
// frame owned by the destination Task stays intact and still yields its value.
// The expected violation count is pinned by kExerciseViolations.
constexpr std::size_t kExerciseViolations = 7;

auto ExerciseAwaitViolations(AwaitViolationResults* out) -> lume::Task<void> {
  // A default-constructed Task is a supported empty task. Consuming it leaves
  // it moved-from, so a second await counts.
  lume::Task<int> empty;
  out->default_first = co_await MoveOut(empty);
  out->default_second = co_await MoveOut(empty);

  // Awaiting a moved-from Task must not touch the frame its destination owns.
  lume::Task<int> live = ValueTask(42);
  lume::Task<int> owner = MoveOut(live);
  out->moved_value = co_await MoveOut(live);

  // Moving an already moved-from Task keeps the destination invalid.
  lume::Task<int> moved_again = MoveOut(live);
  out->moved_again_value = co_await MoveOut(moved_again);

  out->owned_value = co_await MoveOut(owner);

  // A Task consumed by an earlier co_await is moved-from for a second await.
  lume::Task<int> consumed = ValueTask(21);
  out->consumed_first = co_await MoveOut(consumed);
  out->consumed_second = co_await MoveOut(consumed);

  // Releasing frame ownership to the scheduler also leaves the Task empty.
  lume::Task<int> released = ValueTask(7);
  auto handle = released.ReleaseHandle();
  out->released_value = co_await MoveOut(released);
  handle.destroy();

  // Task<void> has no value to return, so the counter is the only observable
  // result of awaiting a moved-from or consumed void task.
  lume::Task<void> empty_void;
  co_await MoveOut(empty_void);
  co_await MoveOut(empty_void);

  lume::Task<void> live_void = VoidTask();
  lume::Task<void> void_owner = MoveOut(live_void);
  co_await MoveOut(live_void);
  co_await MoveOut(void_owner);
}

auto TestAwaiterContract() -> bool {
  // A default Awaiter has a null handle: await_ready is true and await_resume
  // returns a value-initialized T without counting a violation.
  const std::size_t before_empty = lume::PromiseBase::AwaitViolations();
  lume::Task<int>::Awaiter empty_awaiter{lume::Task<int>::Handle{}};
  if (!empty_awaiter.await_ready() || empty_awaiter.await_resume() != 0) {
    return false;
  }
  if (lume::PromiseBase::AwaitViolations() != before_empty) {
    return false;
  }

  // Moving an Awaiter transfers the frame to the destination and leaves the
  // source moved-from. Resuming the moved-from source returns T{} and counts;
  // the destination still owns the (never started) frame and releases it on
  // scope exit.
  lume::Task<int>::Awaiter source = std::move(ValueTask(9)).operator co_await();
  const lume::Task<int>::Awaiter owner = MoveOut(source);
  if (!source.await_ready()) {
    return false;
  }
  const std::size_t before_moved = lume::PromiseBase::AwaitViolations();
  if (source.await_resume() != 0) {
    return false;
  }
  if (lume::PromiseBase::AwaitViolations() != before_moved + 1) {
    return false;
  }
  if (owner.await_ready()) {
    return false;
  }

  // Calling await_resume() before the task completed used to be assert-only.
  // It now counts and returns the default-initialized value instead of reading
  // an incomplete result silently.
  lume::Task<int>::Awaiter lazy = std::move(ValueTask(13)).operator co_await();
  if (lazy.await_ready()) {
    return false;
  }
  const std::size_t before_premature = lume::PromiseBase::AwaitViolations();
  if (lazy.await_resume() != 0) {
    return false;
  }
  if (lume::PromiseBase::AwaitViolations() != before_premature + 1) {
    return false;
  }

  // The void Awaiter reports a premature resume through the same counter.
  lume::Task<void>::Awaiter lazy_void = std::move(VoidTask()).operator co_await();
  if (lazy_void.await_ready()) {
    return false;
  }
  const std::size_t before_premature_void = lume::PromiseBase::AwaitViolations();
  lazy_void.await_resume();
  return lume::PromiseBase::AwaitViolations() == before_premature_void + 1;
}

auto TestMovedTaskAwaits() -> bool {
  lume::CoroutineScheduler scheduler;

  int from_default = -1;
  int from_moved_task = -1;
  int from_value = -1;
  bool void_ok = false;
  const std::size_t before_defaults = lume::PromiseBase::AwaitViolations();
  scheduler.Schedule(AwaitDefaults(&from_default, &from_moved_task, &from_value, &void_ok));
  scheduler.BeginFrame(std::chrono::nanoseconds{0});
  scheduler.RunReady(64);
  if (from_default != 0 || from_moved_task != 0 || from_value != 5 || !void_ok) {
    return false;
  }
  // AwaitDefaults has two moved-from awaits (Task<int> and Task<void>); the
  // default-constructed tasks and the live task do not count.
  if (lume::PromiseBase::AwaitViolations() != before_defaults + 2) {
    return false;
  }

  AwaitViolationResults results;
  const std::size_t before_exercise = lume::PromiseBase::AwaitViolations();
  scheduler.Schedule(ExerciseAwaitViolations(&results));
  scheduler.RunReady(64);
  if (results.default_first != 0 || results.default_second != 0 || results.moved_value != 0 ||
      results.owned_value != 42 || results.moved_again_value != 0 || results.consumed_first != 21 ||
      results.consumed_second != 0 || results.released_value != 0) {
    return false;
  }
  if (lume::PromiseBase::AwaitViolations() != before_exercise + kExerciseViolations) {
    return false;
  }
  return true;
}

}  // namespace

auto main() -> int {
  if (!TestAwaiterContract() || !TestMovedTaskAwaits()) {
    return 1;
  }

  std::println("test_task: ok");
  return 0;
}
