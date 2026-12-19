# Lume Coroutine Runtime

Status: current runtime notes for v0.1.6. Items marked "planned" are not
implemented in this revision. This document defines how coroutines are used,
how they are scheduled, and what they must never do; section 12 of
[architecture.md](architecture.md) summarizes the same invariants.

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
- anything that must run at a fixed rate with no suspension (that is an
  `AnimationController` ticked by `AnimationScheduler`),
- anything that blocks.

## 2. Execution model

There is one coroutine scheduler. It runs on the UI thread, inside the frame
pipeline, in the `Resume` phase. It is not thread-safe and does not need to be.

```
Frame N:
  drain events
  tick animations      (AnimationScheduler::Tick; O(active controllers))
  resume coroutines    (CoroutineScheduler::RunReady, bounded budget)
  build                (WidgetTree::Build, before scene sampling)
  sample scene generation; skip paint when nothing changed
  layout -> paint -> submit -> wait for presentation
  wait for the next frame deadline
```

A coroutine may run only during `resume`. It may:

- update application state,
- mark widgets dirty or call `SetState`,
- start or stop animation controllers,
- schedule another coroutine,
- suspend on a frame, timer, or animation.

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
  scheduled (detached) task transfers ownership to the scheduler. A
  default-constructed `Task` has no frame; awaiting it completes immediately
  with a default value. Awaiting a moved-from, released, or consumed `Task`, a
  moved-from awaiter, or resuming before completion increments
  `PromiseBase::AwaitViolations()` (thread-local) and still returns `T{}` /
  completes for `Task<void>` instead of silently taking the normal path.
- Invalid scheduler resumes - a `kFrame`/`kTimer` waiter passed to `Resume`,
  another scheduler's waiter, or a null handle/owner - increment
  `CoroutineScheduler::ResumeViolations()` and leave wait lists untouched.
  `kFrame`/`kTimer` waiters still resume at their normal frame/timer time.
  These counters are the release-build (NDEBUG) contract: no silent hang and no
  abort. Valid external/ready/none resumes behave as before.
- Non-throwing: `unhandled_exception` terminates. Fallible work returns a
  status value or error type as the task value; there is no built-in
  `Result<T>` alias in this revision.
- No cancellation token: there is no per-task cancel API. Destroying a caller
  `Task` destroys its frame; destroying the scheduler tears down pending
  detached roots. See section 7.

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
6. A detached root owns its await chain: a child task records its parent
   promise, and the scheduler destroys the detached root when the chain
   completes. Resuming a frame that suspended on another awaitable follows the
   chain rather than resuming the child handle out of band.
7. Destroying a `CoroutineScheduler` detaches external waiters (for example
   animation waiters), then destroys pending detached roots before any frame is
   destroyed. A retained `AnimationController` checks a weak scheduler lifetime
   token before resuming a waiter.
8. Destroying an `AnimationController` cancels waiters parked on it. Destroying
   an `AnimationScheduler` (or calling `Clear`) stops every retained controller,
   which wakes its waiters; completion callbacks do not run for a cancel.

## 4. Scheduler

`CoroutineScheduler` is an intrusive, single-threaded scheduler.

Data structures:

- **Ready queue:** an intrusive singly linked list. The link node lives inside
  the coroutine promise, so scheduling allocates nothing.
- **Frame waiters:** an intrusive list of coroutines waiting for the next frame.
  Frame waiters move to the ready queue at `BeginFrame`.
- **Timer heap:** a min-heap of intrusive scheduler nodes ordered by deadline
  and sequence number. Adding a timer may grow the vector; the ready and
  frame-waiter paths stay allocation-free.
- **External waiters:** an intrusive list of coroutines parked by a
  non-scheduler awaitable. Animation controllers use it; `CoroutineScheduler`
  calls the owner's cleanup hook during teardown. Signal waiters are planned
  (section 5.3) and have no list yet.

The scheduler takes a per-frame resume budget from the caller. The
`Application` loop calls `RunReady(256)`; benchmarks use larger budgets. When
the budget is exhausted, remaining ready coroutines stay queued for the next
frame. This prevents a coroutine that reschedules itself from starving layout
and paint.

`BeginFrame(timestamp)`:

1. Update the current `FrameTiming` (frame number, timestamp, delta) so
   `NextFrame()` awaiters resume with the new timestamp.
2. Move frame waiters to the ready queue.
3. Move expired timers to the ready queue.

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
wake the UI thread by itself; the coroutine resumes at the first `BeginFrame`
at or after the deadline, on the UI loop's frame cadence. A sleep of zero or
less is a no-op.

### 5.3 Signal (planned)

A signal awaiter is not implemented in v0.1.6. The planned shape is:

```cpp
template <typename T>
auto Wait(Signal<T>& signal) -> SignalAwaiter<T>;
```

A signal would wake one or all waiters and would not latch an emission that
happened before the wait.

### 5.4 Animation

```cpp
auto controller.Wait() -> AnimationAwaiter;
```

Suspends the calling UI coroutine until the controller reaches its end value or
is cancelled. The controller itself is ticked by `AnimationScheduler`; the
coroutine is resumed by `CoroutineScheduler::Resume` at completion or
cancellation. This keeps the per-frame math in the controller and the
sequencing in a coroutine.

`Wait()` returns no value; read `controller.Value()` and `IsCancelled()` after
the await. A controller that is already terminal completes immediately.
`AnimationScheduler::Add` starts the controller, and `Application::AddAnimation`
forwards to it. Keep the controller alive for the wait; destroying it cancels
the waiting coroutines. A terminal `Stop()` wakes waiters without running the
completion callback.

### 5.5 Gesture (planned)

A gesture awaiter is not implemented in v0.1.6. The planned shape is:

```cpp
auto NextGestureEvent(GestureArena& arena) -> GestureAwaiter;
```

It would bridge high-level sequences such as long-press-then-drag while the
gesture recognizer remains a state machine updated by input events.

## 6. Animation controllers versus coroutines

- **Opacity changes every frame for 200 ms:** `AnimationController` ticked by
  `AnimationScheduler`; O(1) per frame, no coroutine resume per frame.
- **Run animation A, then B, then C:** a coroutine awaits each controller;
  readable sequencing with three resumes total.
- **Wait for a font, then rebuild:** a coroutine awaiting a signal (planned;
  see section 5.3).
- **Track pointer movement:** gesture state machine; events are high frequency
  and must not allocate per move.
- **Long press, then drag, then fling:** recognizer state machine plus a
  coroutine for the application-level sequence.
- **Debounce a text field:** timer (`Sleep`) plus a coroutine; simple and rare.

There is no public `Ticker` class in v0.1.6. The per-frame math lives in
`AnimationController`, and `AnimationScheduler` retains active controllers,
ticks them in insertion order, and removes finished or cancelled controllers at
the end of a tick. `AnimationScheduler::Tick(delta)` returns true when at least
one running controller advanced, which is the signal `Application` uses to paint
a frame. `AnimationController` exposes `Start`, `Stop`, `Advance`, `Wait`,
`Value`, `IsRunning`, `IsFinished`, `IsCancelled`, `SetOnUpdate`, and
`SetOnComplete`. A generic ticker abstraction can be added later if
non-animation per-frame objects need the same treatment.

## 7. Cancellation

v0.1.6 still has no user-facing cancellation token. A task is cancelled by
destroying it: the frame destructor runs and releases captured objects. The
scheduler does not resume a destroyed frame. Destroying a `CoroutineScheduler`
tears down pending detached roots and detaches external waiters. A scheduled
detached task is owned by the scheduler until it completes; there is no API to
remove one particular scheduled task without destroying the scheduler.

This is deliberately deferred. A cancellation API needs an intrusive waiter
handle and a defined cleanup point. When it lands, every long-running awaitable
will check the token in `await_resume`, and the scheduler will remove cancelled
waiters lazily.

## 8. Allocation

The coroutine frame is one allocation per task. This is acceptable for
animations and interactions, which are rare compared with layout nodes. The
frame allocator is still pooled to avoid a general-purpose allocator call on
every animation start.

- `promise_type::operator new(size)` uses a thread-local size-class pool
  (64, 128, 256, 512 bytes; larger frames go to the global allocator).
- `promise_type::operator delete(ptr, size)` returns the block to the pool.
- The pool is destroyed at thread exit. Frames must not outlive the UI thread.
- No other coroutine machinery allocates: ready links live in the promise, and
  frame, timer, and external (animation) waiters are intrusive.

## 9. Composition

v0.1 provides sequential composition directly with `co_await`. `WhenAll` and
`WhenAny` are planned; they need a fixed-arity state machine and a completion
countdown, and they are not part of the current runtime.

## 10. Frame ordering guarantees

For a coroutine started in frame N:

- `co_await NextFrame()` resumes in frame N+1 at the earliest.
- An animation started from a coroutine during `Resume` gets its first tick in
  frame N+1, because `AnimationScheduler::Tick` runs before `Resume`.
- A coroutine that calls `SetState` or marks widgets dirty during `Resume` is
  included in the build pass of the same frame N, and the build pass runs
  before scene sampling.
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

Use an `AnimationController` ticked by the scheduler instead.

```cpp
// Wrong: touches the widget tree from a render-thread callback.
OnPresented([this] { widget_->SetOpacity(0.5F); });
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

## 12. Test coverage

The runtime behavior is covered by `tests/test_task.cpp`,
`tests/test_coroutine.cpp`, `tests/test_animation.cpp`,
`tests/test_animation_lifetime.cpp`, and `tests/test_bench_coroutine.cpp`.
Pinned cases include:

- `NextFrame` resumes once per frame; a task scheduled during `RunReady` runs in
  the same drain if budget remains; the budget defers the remainder.
- Timer and frame wake-ups for nested tasks; default and moved-from `Task`
  values; scheduler destruction and animation waiter pruning.
- Animation completion, `Stop`, `Clear`, multiple waiters, and controller
  destruction.
- Warm-path resume allocation count is zero; the resume budget is enforced in
  the release profile by `test_bench_coroutine`.
