# Coroutines

Lume coroutines express sequences that span frames. `Task<T>`, `CoroutineScheduler`,
and the built-in awaiters are UI-thread-only; this page defines their contract,
and [architecture.md](architecture.md#12-coroutines-and-animation-lifetime)
summarizes the invariants.

## Model and boundaries

Use coroutines for linear sequencing over time: animations, gesture sequences,
transitions, and loading chains. They are a control-flow tool, not a rendering or
event mechanism.

- **Run on the UI thread** in the frame pipeline's `Resume` phase:
  `AnimationScheduler::Tick`, then `CoroutineScheduler::BeginFrame(timestamp)` and
  `RunReady(256)`, then `WidgetTree::Build`, sampling, layout, and paint.
- **May** update application state, call `SetState` or mark widgets dirty, start
  or stop controllers, schedule other tasks, and suspend on a frame, timer, or
  animation.
- **Must not** call layout, paint, or build; touch Tgfx; block on mutexes,
  condition variables, I/O, or `std::this_thread::sleep_for`; or assume it resumes
  in the frame in which it suspended.
- The scheduler is **not thread-safe**. Resuming one coroutine may schedule
  another; a newly scheduled coroutine runs in the same `RunReady` drain if
  budget remains.
- Do not use coroutines for per-pointer-move handling, per-node layout or paint,
  the render thread, or fixed-rate work with no suspension (use an
  `AnimationController`).

`Application::Schedule(Task<void>)` forwards to the application's scheduler;
`Application::AddAnimation` adds a controller. Tests may create a
`CoroutineScheduler` and call `BeginFrame`/`RunReady` directly.

## `Task<T>`

`Task<T>` is lazy and move-only. Creating it allocates a frame but runs no user
code until the first resume, when it is awaited or scheduled. Awaiting uses
**symmetric transfer**, so nested awaits do not grow the C++ stack. Exactly one
`Task` owns its frame. A default-constructed `Task` has no frame; awaiting it
completes immediately with `T{}`. `Task<void>` is a specialization.

- **Cannot throw**: `unhandled_exception()` calls `std::terminate()`. Return a
  status or error value as the task value; there is no built-in `Result<T>`.
- **No cancellation token**: destroying a task or the scheduler cancels (see
  [Lifetime and cancellation](#lifetime-and-cancellation)).
- `Schedule` accepts `Task<void>` only; wrap a value-returning task in a
  `Task<void>` that awaits it.

Contract violations fail closed in debug and release builds with a deterministic
fallback and a counter instead of a hang or abort:

| Case | Counter | Result |
| --- | --- | --- |
| Default-constructed `Task` | none | immediate `T{}` / completion |
| Moved-from, released, or already-consumed `Task`; moved-from awaiter; `await_resume` before completion | `PromiseBase::AwaitViolations()` increments (thread-local) | `T{}` / immediate completion |

A default-constructed `Task` does not count on its first await; after that await
it is moved-from, so a second await counts. Both this counter and
`ResumeViolations()` are part of the **release-build (NDEBUG) contract**: a
contract violation never silently hangs or aborts.

## Lifetime and cancellation

1. A `Task` that is neither awaited nor scheduled destroys its frame when the
   `Task` is destroyed.
2. Awaiting keeps the child frame alive until the await expression ends; the
   child records its parent promise.
3. `Schedule` transfers the frame to the scheduler, which destroys the detached
   root when the coroutine completes. A detached root owns its await chain, and
   resuming a child follows the chain.
4. A detached task must be safe to destroy at **any suspension point**: capture
   by value or `weak_ptr`, never by reference to a temporary or a stack object
   whose scope may end first.
5. Destroying a pending task cancels it: the frame destructor runs and releases
   captures. No user cleanup runs unless you wrote a destructor or scope guard.
6. Destroying a `CoroutineScheduler` expires its **lifetime token**, detaches
   external waiters (for example animation waiters), then destroys pending
   detached roots. A retained `AnimationController` checks the weak token before
   resuming a waiter.
7. Destroying an `AnimationController` cancels waiters parked on it. Destroying
   an `AnimationScheduler`, or calling `AnimationScheduler::Clear()`, stops every
   retained controller and wakes its waiters; completion callbacks do not run for
   a cancel.

There is **no user-facing cancellation token** and no API to remove one
scheduled task; a scheduled detached task belongs to the scheduler until it
completes or the scheduler is destroyed.

## Scheduler

`CoroutineScheduler` is intrusive and single-threaded. A `SchedulerNode` lives
in the promise, so queueing does not allocate.

| Structure | Behavior |
| --- | --- |
| Ready queue | intrusive FIFO; `Schedule` and wake-ups enqueue, `RunReady` pops |
| Frame waiters | intrusive list; `NextFrame` parks here, `BeginFrame` moves all to ready |
| Timer heap | min-heap by deadline then sequence; `BeginFrame` moves timers with `deadline <= timestamp` to ready |
| External waiters | intrusive list for non-scheduler awaitables such as animation; the owner calls `Resume`; scheduler teardown runs each owner's cleanup hook |

`BeginFrame(timestamp)` increments `frame_number`, sets `timestamp` and `delta`
(zero on the first frame), and moves frame waiters and expired timers to ready.
`RunReady(budget)` resumes at most `budget` ready coroutines and returns the
count. `Application` calls `RunReady(256)`; leftover ready coroutines wait for
the next frame, so a self-rescheduling coroutine cannot starve layout and paint.

`Resume(promise)` wakes an external or explicitly tracked waiter:

| Node state or call | Effect |
| --- | --- |
| `kExternal` | unlink from the external list and queue ready |
| `kReady` | coalesce; no duplicate queue entry, no violation |
| `kNone` | queue ready (valid for an explicit wake-up) |
| `kFrame` or `kTimer` | **refused**: `ResumeViolations()` increments; the node stays in its list and still wakes at its frame or timer time |
| null handle or owner | **refused** and counted; nothing is queued |
| called while a different scheduler runs `RunReady` | **refused** and counted; wait lists are untouched |

`ResumeViolations()` is cumulative per scheduler. Valid external, ready, and none
resumes are unchanged; for those states, `Resume` from outside any `RunReady` is valid.
`CoroutineScheduler::Current()`, `Timing()`, and `Lifetime()` expose the running
scheduler, current timing, and liveness token.

**Wait registration also fails closed in every build.** `NextFrame()`/`Sleep()`/an
external waiter register a `SchedulerNode` through `AddFrameWaiter`, `AddTimer`, or
`AddExternalWaiter`; each accepts only a non-null handle whose node is in
`WaitState::kNone`. A null handle or a node already queued or parked in any list
is refused and counted in **`CoroutineScheduler::WaiterViolations()`** without
touching any list, the node's state, or its registration fields. The original
registration then still wakes through its normal path; valid registrations never
increment the counter. This contract holds in release builds as well as debug,
and is separate from `ResumeViolations()`.

## Awaiters

| Awaiter | Contract |
| --- | --- |
| `NextFrame()` | Suspends to the start of the next frame and returns the new `FrameTiming{frame_number, timestamp, delta}`; never returns the same frame twice. |
| `Sleep(duration)` | Suspends until the first `BeginFrame` at or after the last frame timestamp plus `duration`; a duration `<= 0` is a no-op. It does not wake the UI thread; resume follows the frame cadence. |
| `controller.Wait()` | Parks on an `AnimationController` and resumes when it completes or is cancelled. Returns no value: read `Value()` and `IsCancelled()` after the await. An already-terminal controller completes immediately. |

`NextFrame` and `Sleep` require a current `CoroutineScheduler` and assert when none
is running.

`Wait()` registers an external waiter in the current `CoroutineScheduler` and is
resumed through `Resume`; with no current scheduler it continues immediately
rather than parking (debug builds assert). Keep the controller alive for the
wait. `AnimationScheduler::Add` starts a controller and `Application::AddAnimation`
forwards to it. `Stop` cancels a run, wakes waiters, and skips `on_complete`.

**Planned, not implemented:** signal waiters (`Wait(Signal<T>&)`), a gesture
awaiter (`NextGestureEvent(GestureArena&)`), `WhenAll`/`WhenAny`, and a
cancellation API. The runtime provides only `NextFrame`, `Sleep`, and
`AnimationController::Wait`.

## Animation controllers versus coroutines

`AnimationController` holds the per-frame math; `AnimationScheduler` ticks
retained controllers and removes finished or cancelled ones at the end of a tick.
`Tick(delta)` returns true when at least one running controller advanced.
`Start` starts a new run from a terminal state; `Stop` is a terminal cancel (a
no-op once finished); `Advance` returns true at completion or cancellation;
`Value()`, `IsRunning()`, `IsFinished()`, and `IsCancelled()` report state.
`SetOnUpdate` and `SetOnComplete` callbacks are snapshotted, so they may replace
themselves or call `Stop`/`Clear` safely. There is no public `Ticker`; add a
generic ticker only if non-animation per-frame work needs one.

| Work | Use |
| --- | --- |
| Opacity changing every frame for 200 ms | `AnimationController` ticked by `AnimationScheduler`; no coroutine resume per frame |
| Run animation A, then B, then C | Coroutine awaiting each controller: three resumes total |
| Wait for a font or image, then rebuild | Coroutine awaiting a signal (planned) |
| Track pointer movement | Recognizer state machine; no coroutine per event |
| Long press, then drag, then fling | Recognizer state machine plus a coroutine for the application sequence |
| Debounce a text field | `Sleep` plus a coroutine |

## Frame ordering

For a coroutine running in frame N:

- `co_await NextFrame()` resumes in frame **N+1** at the earliest.
- An animation started during `Resume` first ticks in **N+1**, because
  `AnimationScheduler::Tick` runs before `Resume`.
- An animation that completes during `Tick` wakes its waiters in time for the
  same frame's `RunReady`.
- `SetState` and dirty marks made during `Resume` are included in frame N's
  `WidgetTree::Build`, before scene sampling.
- `Application::Stop()` takes effect after the current frame's submit; the
  shutdown path runs no user code reentrantly.

## Allocation and tests

A task's frame is one allocation, served from a **thread-local size-class pool**
(64, 128, 256, and 512 bytes; larger frames use the global allocator) and reused
on delete; the pool is destroyed at thread exit. Frames must not outlive the UI
thread. Scheduling and resuming allocate nothing: ready links live in the
promise, and frame, timer, and external waiter nodes are intrusive. The timer
heap's vector may grow when timers are added, and an `AnimationController`'s
waiter list may grow when waiters are added.

- `tests/test_task.cpp` covers default, moved-from, released, and consumed awaits
  and `PromiseBase::AwaitViolations()`.
- `tests/test_coroutine.cpp` covers nested tasks, `NextFrame`/`Sleep`, external
  and unregistered resumes, and every refused-resume path with `ResumeViolations()`.
- `tests/test_animation.cpp`, `tests/test_animation_callbacks.cpp`, and
  `tests/test_animation_lifetime.cpp` cover sequences, restart, multiple waiters,
  `Stop`/`Clear`, reentrant callbacks, controller destruction, and scheduler
  teardown.
- `tests/test_bench_coroutine.cpp` checks zero warm-path resume allocations and
  the release timing budget for resume.

## Anti-patterns

```cpp
// Wrong: one coroutine resume and one allocation per frame.
Task<void> Animate() {
  for (int i = 0; i < 60; ++i) {
    co_await NextFrame();
    SetOpacity(i / 60.0F);
  }
}
```

Use an `AnimationController` ticked by `AnimationScheduler` instead. Do not block
inside a coroutine with `std::this_thread::sleep_for`; use `Sleep`. A detached
task must capture by value or `shared_ptr`, never a stack reference. A callback
on the render thread must post an event rather than touch widgets directly.
