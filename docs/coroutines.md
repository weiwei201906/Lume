# Lume Coroutine Runtime

Status: design baseline for v0.1. This document defines how coroutines are
used, how they are scheduled, and what they must never do.

## 1. Why coroutines

Lume needs readable sequencing for things that happen over time:

- an animation that waits for a frame, updates state, and completes,
- a gesture that waits for a long press, then follows a drag, then decides
  between a fling and a cancel,
- a page transition that runs several animations and waits for all of them,
- application code that waits for a font or an image to load.

Callbacks turn these into nested state machines. Coroutines keep the sequence
linear. They are a control-flow tool, not a rendering or event mechanism.

Coroutines are not used for:

- per-pointer-move handling,
- per-node layout or paint,
- the render thread,
- anything that must run at a fixed rate with no suspension (that is a ticker),
- anything that blocks.

## 2. Execution model

There is one coroutine scheduler. It runs on the UI thread, inside the frame
pipeline, in the `Resume` phase. It is not thread-safe and does not need to be.

```
Frame N:
  drain events
  run tickers          (animation math, O(number of active tickers))
  resume coroutines    (bounded budget)
  build -> layout -> paint -> submit
  wait for wake or deadline
```

A coroutine may run only during `resume`. It may:

- update application state,
- mark elements dirty,
- start or stop tickers,
- schedule another coroutine,
- suspend on a frame, timer, signal, or animation.

It may not:

- call layout or paint,
- touch Tgfx,
- block on a mutex, condition variable, I/O, or `std::this_thread::sleep_for`,
- assume it resumes in the same frame in which it suspended.

The scheduler is reentrancy-safe: resuming one coroutine may schedule another,
and the newly scheduled coroutine runs in the same drain loop if the budget
allows.

## 3. Task type

`Task<T>` is a lazy, move-only coroutine handle.

```cpp
template <typename T = void>
class Task {
 public:
  struct promise_type;
  // ...
};
```

Properties:

- Lazy start: creating a `Task` does not run any code. The first resume happens
  when it is awaited or scheduled.
- Symmetric transfer: awaiting a task transfers control to the child without
  growing the C++ stack. Completing the child transfers control back to the
  parent.
- Single ownership: exactly one `Task` object owns the coroutine frame. A
  scheduled (detached) task transfers ownership to the scheduler.
- Non-throwing: `unhandled_exception` terminates. Fallible work returns
  `Result<T>` as the task value.
- Cancellation-aware: every suspension point is allowed to observe a cancelled
  token and return early.

`Task<void>` is a specialization because C++ requires exactly one of
`return_void` and `return_value`.

### Lifetime rules

1. A `Task` that is neither awaited nor scheduled destroys its frame when the
   `Task` is destroyed.
2. Awaiting a task keeps the child frame alive until the await expression ends.
3. Scheduling a task transfers the frame to the scheduler. The scheduler
   destroys the frame when the coroutine finishes.
4. A detached task must be safe to destroy at any suspension point. It must not
   hold a reference to a stack object that outlives its scope; awaiters and
   lambdas capture by value or by `weak_ptr`, never by raw reference to a
   temporary.
5. Destroying a pending task cancels it; the frame destructor runs, releasing
   captured values. It does not run user cleanup code unless the user wrote a
   destructor or a scope guard.

## 4. Scheduler

`CoroutineScheduler` is an intrusive, single-threaded scheduler.

Data structures:

- **Ready queue:** an intrusive singly linked list. The link node lives inside
  the coroutine promise, so scheduling allocates nothing.
- **Frame waiters:** an intrusive list of coroutines waiting for the next frame.
  The whole list is spliced into the ready queue at `BeginFrame`.
- **Timer heap:** a `std::vector<TimerNode>` min-heap ordered by deadline and
  sequence number. `reserve` is sized at startup; growth is measured and is not
  expected in steady state.
- **Signal waiters:** an intrusive list per signal, or a single list for global
  events. A signal wakes all waiters or one waiter, depending on the awaiter.

The scheduler keeps a budget per frame (default 4096 resumes). When the budget
is exhausted, remaining ready coroutines stay queued for the next frame. This
prevents a coroutine that reschedules itself from starving layout and paint.

`BeginFrame(timing)`:

1. Move expired timers to the ready queue.
2. Move frame waiters to the ready queue.
3. Set the current `FrameTiming` so `NextFrame()` awaiters resume with the new
   timestamp.
4. Return the number of ready coroutines for metrics.

`RunReady(budget)`:

```
while budget > 0 and ready not empty:
    pop a node
    if handle.done():
        destroy detached frame
        continue
    handle.resume()
    if handle.done():
        destroy detached frame
    --budget
```

A coroutine that completes without a continuation is a detached task and is
destroyed here. A coroutine that completes with a continuation transfers to the
parent; the parent's `Task` object still owns the child frame.

## 5. Awaiters

### 5.1 NextFrame

```cpp
struct FrameTiming {
  std::uint64_t frame_number;
  std::chrono::nanoseconds timestamp;
  std::chrono::nanoseconds delta;
};

auto NextFrame() -> NextFrameAwaiter;
```

Suspends until the start of the next frame and returns the new `FrameTiming`.
This is the fundamental awaitable for animation and interaction code. It never
returns the same frame twice.

### 5.2 Sleep

```cpp
auto Sleep(std::chrono::nanoseconds duration) -> SleepAwaiter;
```

Suspends until the first frame boundary at or after the deadline. It does not
wake the UI thread by itself; the frame deadline is part of the UI loop's
`wake_semaphore.try_acquire_until` calculation. A sleep of zero or less is a
no-op.

### 5.3 Signal

```cpp
template <typename T>
auto Wait(Signal<T>& signal) -> SignalAwaiter<T>;
```

Suspends until the signal is emitted. A signal may wake one or all waiters. A
signal emitted before the wait is not latched unless the signal type says so;
this keeps the semantics explicit.

### 5.4 Animation

```cpp
auto controller.Wait() -> AnimationAwaiter;
```

Suspends the calling UI coroutine until the controller reaches its end value.
The controller itself is ticked by `AnimationScheduler`; the coroutine is
resumed once, at completion, by `CoroutineScheduler::Resume`. This keeps the
per-frame math in the ticker and the sequencing in a coroutine.

`Wait()` returns no value; read `controller.Value()` after the await. A
controller that is already finished completes immediately. The controller must
outlive the coroutine (the animation scheduler or the application owns it).

### 5.5 Gesture

```cpp
auto NextGestureEvent(GestureArena& arena) -> GestureAwaiter;
```

Used by high-level sequences such as long-press-then-drag. The gesture
recognizer itself is a state machine updated by input events; the awaiter is
only a bridge for application code that wants to write the sequence linearly.

## 6. Tickers versus coroutines

| Need | Mechanism | Reason |
|---|---|---|
| Opacity changes every frame for 200 ms | `AnimationController` + ticker | O(1) per frame, no coroutine resume per frame |
| Run animation A, then B, then C | coroutine awaiting each controller | readable sequencing, three resumes total |
| Wait for a font, then rebuild | coroutine awaiting a signal | natural async shape |
| Track pointer movement | gesture state machine | events are high frequency; no allocation per move |
| Long press, then drag, then fling | recognizer state machine + coroutine for the app-level sequence | hot path stays allocation-free |
| Debounce a text field | timer + coroutine | simple and rare |

A ticker is an object with:

```cpp
class Ticker {
 public:
  virtual auto Tick(std::chrono::nanoseconds delta) -> bool = 0;  // true = keep
  virtual void Cancel() = 0;
};
```

Tickers are stored in an intrusive list and ticked in insertion order. A ticker
that returns false is removed and its completion continuation is scheduled.
Tickers mark elements dirty only when a value actually changes.

## 7. Cancellation

v0.1 has no cancellation token. A task is cancelled by destroying it: the
frame destructor runs and releases captured objects. The scheduler does not
resume a destroyed frame, so a caller that destroys a scheduled task must first
remove it from the scheduler (this is not exposed yet).

This is deliberately deferred. A cancellation API needs an intrusive waiter
handle and a defined cleanup point; adding it before animations exist would
only add unused state. When it lands, every long-running awaitable will check
the token in `await_resume`, and the scheduler will remove cancelled waiters
lazily.

## 8. Allocation

The coroutine frame is one allocation per task. This is acceptable for
animations and interactions, which are rare compared with layout nodes. The
frame allocator is still pooled to avoid a general-purpose allocator call on
every animation start.

- `promise_type::operator new(size)` uses a thread-local size-class pool
  (64, 128, 256, 512 bytes; larger frames go to the global allocator).
- `promise_type::operator delete(ptr, size)` returns the block to the pool.
- The pool is destroyed at thread exit. Frames must not outlive the UI thread.
- No other coroutine machinery allocates: ready links live in the promise,
  frame waiters are intrusive, and signal waiters are intrusive.

## 9. Composition

v0.1 provides sequential composition directly with `co_await`. `WhenAll` and
`WhenAny` are planned; they need a fixed-arity state machine and a completion
countdown, and they are not part of the current runtime.

## 10. Frame ordering guarantees

For a coroutine started in frame N:

- `co_await NextFrame()` resumes in frame N+1 at the earliest.
- An animation started during frame N gets its first tick in frame N+1.
- A coroutine that marks elements dirty during `Resume` is included in the
  build phase of the same frame N.
- A coroutine that calls `Application::Stop()` takes effect after the current
  frame's submit; the shutdown path does not run user code reentrantly.

These guarantees make animation and layout deterministic enough to test.

## 11. Anti-patterns

Rejected in review:

```cpp
// Wrong: one coroutine resume per frame, one allocation per frame.
Task<void> Animate() {
  for (int i = 0; i < 60; ++i) {
    co_await NextFrame();
    SetOpacity(i / 60.0F);
  }
}
```

Use a controller and a ticker instead.

```cpp
// Wrong: touches the element tree from a render-thread callback.
OnPresented([this] { element_->MarkDirty(); });
```

Post an event; the UI thread applies it.

```cpp
// Wrong: captures a stack reference in a detached task.
void Start() {
  float value = 0.0F;
  scheduler.Schedule(Animate(value));  // dangling after Start returns
}
```

Capture by value or by `shared_ptr`.

```cpp
// Wrong: blocking inside a coroutine.
co_await Something();
std::this_thread::sleep_for(16ms);  // blocks the UI thread
```

Use `Sleep`, which yields to the frame loop.

## 12. Test plan

- A task that awaits `NextFrame` ten times resumes exactly once per frame.
- A task scheduled during `RunReady` runs in the same frame if budget remains.
- A task that exhausts the budget leaves the remainder for the next frame.
- `WhenAny` cancels the losers and does not resume them.
- A cancelled animation resumes once with a cancelled result and does not tick
  again.
- Frame allocation count is zero after the first ten animations (pool warm).
- 1M resumes complete within the budget in `tests/bench_coroutine.cpp`.
- A task destroyed while suspended releases its captured `shared_ptr`.
