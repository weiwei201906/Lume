# Lume Architecture

Status: current implementation for v0.1.8. This document is normative for the
layout, threading, ownership, and data-flow rules. Code that violates an
invariant here is a bug even if it compiles. Design ideas that are not
implemented are collected in section 19; they are not part of the contract.

## 1. Goals and constraints

Lume is a modern C++23 UI framework built as one mcpp package. It targets
desktop and mobile, uses Tgfx as the only GPU abstraction, Taitank for flexbox
layout, and C++ coroutines for animation and high-level interaction.

Hard constraints:

- C++23 modules, one mcpp package, no header-only public API.
- Google C++ style, clang-tidy clean, `const`-correct, no raw `new`/`delete`.
- ASCII only in source, scripts, documentation, and commit messages.
- Two application-visible threads at most: the UI thread and the render thread.
- The render thread is the only thread that touches Tgfx.
- The UI thread is the only thread that touches the widget tree, Taitank, or
  animation state.
- Framework and render communicate only through bounded SPSC channels plus a
  semaphore protocol. No mutex-protected shared state on the frame path.
- At most one frame is in flight. A missed presentation is fatal; the UI never
  allocates a replacement frame or queues another one behind the stalled frame.
- No unbounded allocation or unbounded queue growth on the frame path.
- Key performance paths have benchmarks with explicit budgets.

Non-goals for the v0.1 line: multiple windows per process, multi-view rendering,
a hot-reload runtime, native screen-reader bridges, full IME composition on all
platforms, and a full Unicode shaping stack. Keyed multi-child reconciliation,
the semantics snapshot, pointer identities/per-pointer capture, hover, selection,
and Win32 IME preedit exist (v0.2). The architecture leaves room for the rest.

## 2. Design principles

1. **One writer per mutable domain.** Every mutable object has exactly one
   owning thread. Cross-thread data is copied, moved, or referenced by an
   immutable handle.
2. **Bounded hand-off.** Every queue is fixed capacity. Backpressure is handled
   by dropping frames or failing closed, never by growing memory or blocking
   input.
3. **Phase-ordered frames.** Input, animation ticks, coroutine resumption,
   build, scene sampling, layout, paint, submit, and present happen in a fixed
   order. No phase may run a later phase's work implicitly.
4. **Build before sampling.** The build pass runs before the UI loop samples the
   scene generation, so a `SetState` during the current tick is visible to the
   paint decision immediately.
5. **Allocation is a measured event.** Steady-state means the unchanged-tree
   frame path: an idle layout fast path plus paint into a reused `Frame`. A
   dirty relayout may allocate inside Taitank; those counts are tracked but are
   not part of the zero-allocation promise.
6. **Weak references are for cycles, not for ownership.** Ownership is always
   explicit and strong. Weak pointers appear only where a back-edge or a
   cross-layer handle would otherwise create a cycle or a lifetime dependency.
7. **Coroutines express sequences, animation controllers express per-frame
   math.** A coroutine is a control-flow tool, not a replacement for a
   controller ticked by the animation scheduler.
8. **The public API is small.** Internals are importable for tests, but the
   root module re-exports only the stable surface.
9. **Fail closed.** A frame reused in flight, an invalid configuration, a
   command-budget overflow, a control-event overflow, or a missed presentation
   is reported or rejected instead of silently corrupting state.

## 3. Layer map

```
+---------------------------------------------------------------+
| Application code                                              |
|   widgets, State objects, routes, user coroutines             |
+---------------------------------------------------------------+
| Framework layer                                               |
|   Widget / WidgetTree / build layer                           |
|   build pass, Taitank layout, paint recording, gestures       |
+---------------------------------------------------------------+
| Engine layer                                                  |
|   EngineState, RenderThread, CoroutineScheduler               |
|   SPSC command/event channels, single in-flight Frame         |
+---------------------------------------------------------------+
| Embedder layer                                                |
|   Tgfx Window/Device/Surface, input pump, present, DPI, fonts |
+---------------------------------------------------------------+
| OS / GPU                                                      |
+---------------------------------------------------------------+
```

The widget layer does not import the embedder. `lume.engine.render` owns the
native window and the replay loop; `lume.app` imports the embedder only to pump
the platform main thread while waiting for window creation, a frame, or
teardown. The widget framework does not import the embedder at all.

"Flat" means the application-facing render API is not a deep inheritance
hierarchy. A widget records commands into a `Frame`; the embedder replays those
commands. There is no renderer class hierarchy exposed to users, and there is
no `Element` or `RenderObject` layer in the current implementation.

## 4. Module map

```
lume                     public root, re-exports the stable surface
lume.core                geometry, color, events, Result, logging
lume.config              cmdline-backed immutable configuration
lume.foundation          SPSC ring, semaphore, Task, scheduler
lume.foundation.ring_queue
lume.foundation.scheduler
lume.foundation.semaphore
lume.foundation.task
lume.render              command stream, Frame, PaintContext
lume.layout              Taitank wrapper and LayoutNode
lume.text                FreeType CPU text metrics and caches
lume.widget              Widget base, WidgetTree, state layer, hit testing, registry
lume.widget.row          Row flex container (Taitank)
lume.widget.column       Column flex container (Taitank)
lume.widget.text         Text widget
lume.widget.button       Button widget
lume.widget.text_field   single-line focusable text input
lume.widget.spacer       flexible empty space
lume.widget.defaults     re-exports the concrete widgets and registration
lume.animation           AnimationController, AnimationScheduler, curves
lume.gesture             GestureDetector (tap and drag)
lume.engine.state        pure engine state machine
lume.engine.render       render thread, events, frame replay
lume.engine              re-exports lume.engine.state and lume.engine.render
lume.embedder            Tgfx window/surface, platform input
lume.app                 Application, FrameGovernor, run(), lifecycle
```

Dependency direction is downward:

```
lume.app -> lume.widget.defaults -> lume.widget -> lume.layout -> lume.core
lume.app -> lume.engine.render -> lume.embedder -> lume.core
                             \-> lume.render -> lume.core
lume.app -> lume.embedder (main-thread pump only)
```

- `lume.render` and `lume.embedder` do not import `lume.widget`.
- `lume.core` imports nothing from Lume.
- `lume.widget` imports `lume.core`, `lume.layout`, `lume.render`, and
  `lume.text`; it does not import the embedder or the engine.
- The root module `lume` re-exports twelve modules: `lume.core`,
  `lume.config`, `lume.foundation`, `lume.render`, `lume.layout`, `lume.text`,
  `lume.widget.defaults`, `lume.animation`, `lume.gesture`, `lume.engine`,
  `lume.embedder`, and `lume.app`.

## 5. Threading model

Exactly two long-lived threads:

- **UI thread** owns the widget tree, `WidgetTree`, Taitank nodes, animation
  controllers, the coroutine scheduler, and `Frame` encoding. It may use the
  framework and the engine API on the command producer side.
- **Render thread** owns the native window, the Tgfx device/context/surface,
  typeface/text caches, command replay, and the platform event pump. It may use
  the embedder, the engine state machine, and the event producer side. On
  macOS the native window and the Tgfx surface are created through
  `PlatformWindow::RunOnWindowThread`, a synchronous main-thread hook; the
  render thread still drives submission and presentation.

Rules:

- `Application::Run` blocks the calling thread and turns it into the UI thread.
  `Run` is not re-entrant; a second call returns 1.
- The render thread is created by `RenderThread::Start`, stopped by
  `RenderThread::Stop`, and joined by `RenderThread::Wait` (the destructor also
  stops and joins as a last resort).
- The UI thread never calls a Tgfx function. The render thread never calls a
  widget function.
- The render thread owns the native window message pump. Input events are
  copied into the event channel and consumed by the UI thread at the next frame
  boundary. There is no GLFW dependency: the embedder creates the platform
  window itself and hands its native handle to Tgfx (WGL on Windows, EGL on
  X11, CGL/Metal on Apple).
- Pointer and key messages become `EngineEvent` values. The UI thread routes
  them through the application's `WidgetTree`: pointer down hit-tests the root,
  captures the hit target, selects the nearest click target in the hit chain,
  and bubbles the event; move/up go to the captured target; key events go only
  to the focused widget. A callback may remove or destroy the widget or an
  ancestor; the tree pins the dispatch chain before invoking callbacks.
- Resize messages become `EngineEventType::kResize` values. The UI thread
  updates the viewport, sets the root width and height, and reruns layout before
  painting the next frame.
- Configuration is parsed once by `mcpplibs.cmdline` into an immutable `Config` snapshot.
  No layer reads argv or global flags after startup. Directly constructed
  `Config` values are checked with `ValidateConfig` before `Run` uses them.
- The UI thread submits one frame and then waits for presentation. This is the
  frame synchronization point. It keeps at most one frame in flight and makes
  backpressure explicit.
- Shared state between the threads is limited to small atomics: `EngineState`
  (advisory), the render-thread `running`/`stop` flags, event-overflow state,
  and drop counters. Events and frames are authoritative; the atomics never
  carry payloads.
- No `std::mutex` on the steady-state frame path. Mutexes are allowed during
  startup, shutdown, font loading, and tests.

### Native teardown order

Tgfx objects retain handles into the native window; releasing them after the
platform window has closed is a use-after-free inside the graphics driver.
`NativeWindow::Close` therefore releases, in order: canvas, surface, text
blobs, typefaces, context, device, Tgfx window, and only then the platform
window/display (`src/embedder/native_window_teardown.h`). The render thread
closes the window on every exit path, once through an explicit close and once
through a destructor guard (`WindowCloser`), and `Close` is idempotent. On
macOS the teardown marshals synchronously to the main thread; `Application`
and `RenderThread::Wait` pump the platform main queue while waiting. The same
main-thread hook creates the CGL/Metal surface in `NativeWindow::BeginFrame`;
Win32 and Linux run the hook directly on the render thread.

The process has no third framework thread. A future worker pool is allowed only
for tasks that return immutable results through the event channel.

## 6. Ownership and lifetime

### 6.1 Widget tree

```
Widget
  std::weak_ptr<Widget> parent_            // back-edge, breaks the cycle
  Widget* parent_raw_                      // hot traversal; cleared with parent_
  WidgetTree* tree_                        // owning tree while mounted, or null
  std::vector<std::shared_ptr<Widget>> children_  // strong ownership
  std::shared_ptr<LayoutNode> layout_      // one Taitank node per widget
```

- Children are strong: a parent owns its children for as long as the parent is
  alive. Parent links are weak; `ParentRaw()` is the lock-free traversal form.
- Each `Widget` owns exactly one `LayoutNode`. Taitank nodes hold raw
  parent/child links that are valid while the widget tree is alive. There is no
  separate `LayoutTree` owner in the current implementation.
- `AddChild` rejects null and self, rejects adding an ancestor (an ownership
  cycle), treats a duplicate child of the same parent as a no-op, and reparents
  a child that already has another parent. It inserts into the layout node
  first; `LayoutNode::InsertChild` validates the insertion and returns `false`
  without changing anything on failure, so a refused insert leaves the widget
  tree intact.
- `LayoutNode::InsertChild` rejects a null child, a self-child, a duplicate of
  the same parent, an out-of-range index (valid range is `[0, ChildCount()]`),
  a measured parent (Text and other measured nodes are leaves), and an ancestor
  cycle. A successful reparent is atomic; a failed Taitank insert rolls the
  child back to its old parent.
- A child may outlive its parent. The parent destructor removes each child from
  the layout node and clears the child's `parent_`, `parent_raw_`, and `tree_`,
  so a surviving child never propagates into freed memory.
- Subtree assembly inside a constructor runs before `weak_from_this()` is
  available. `AdoptChildren`/`AdoptTree` repair weak parent links on mount or
  first layout, and `Mount`/`AdoptTree` associate the whole subtree with its
  tree. `Mount` is the authority for `Parent()` links before the first layout.
- A widget belongs to at most one `WidgetTree`. Reparenting a mounted widget to
  another tree detaches it from the old tree and clears stale focus/capture in
  both trees.

### 6.2 WidgetTree, build layer, and State

`WidgetTree` is the per-root input-routing and lifecycle owner. It owns the root
`shared_ptr`, focus, click target, pointer capture per pointer id, the hovered
widget, the dirty-build queue, its paint `Generation()`, and UI-thread ownership.
`Application` owns one `WidgetTree` for the root passed to `Run`. Public
state-touching methods check `IsOwnerThread()`; calls from another thread are
rejected and counted in `ThreadViolations()` without mutating the tree.

`BuildableWidget` builds either one child (`BuildWidget()`/`Build()`) or a list
(`BuildWidgets()`/`BuildChildren()`). `StatelessWidget` and `StatefulWidget`
override it; a `StatefulWidget` owns a `StateBase` and creates it at mount time.

- A build pass is scheduled by `MarkNeedsBuild`/`SetState`, coalesced in the
  tree's dirty deque with an O(1) per-widget queued marker, and run by
  `WidgetTree::Build()`. `SetState` during a
  build defers to the next pass instead of recursing. One pass runs at most
  1024 builds; remaining dirty widgets stay queued.
- Widgets are the retained elements. `Widget::ReconcileChildren` matches a
  rebuilt child to a retained child by runtime type and `Key` (string or 64-bit
  integer, set with `SetKey`/`Options::WithKey`): same type+key reuses the
  retained widget, refreshes its configuration through `UpdateFrom()`, and
  reconciles its own children; keyed children may reorder without unmounting;
  unkeyed children match by position and runtime type; removed children unmount
  and new ones mount. Duplicate sibling keys throw `std::invalid_argument`
  before mutation; a failed build re-queues the widget.
- `BuildableWidget` owns its built children (also normal entries in
  `children_`). `SetBuiltChild`/`SetBuiltChildren` refuse to steal a child with
  another parent or close an ancestor cycle. A rebuilt `TextField` keeps its
  current text/cursor unless the rebuilt configuration requests a different
  initial text; child State, focus, and animations survive reconciliation.
- `StatefulWidget` owns `std::unique_ptr<StateBase>`. `CreateState` runs at
  mount, then `InitState`, then the first build. `StateBase::SetState` is a
  no-op unless the State is mounted, has an owner, and the owner is attached to
  a tree. On unmount the State is disposed and destroyed; reattaching the same
  widget creates a fresh State. Retaining a child node in the parent State still
  works and is not required for matching type/key children.
- `WidgetTree::Generation()` is per tree. `GlobalSceneGeneration()` and
  `MarkPaintDirty()` remain a thread-local compatibility paint epoch used by the
  application frame loop; legacy static focus/click helpers search only trees
  created on the calling thread plus a thread-local detached slot. See
  [widgets.md](widgets.md) for examples.
- Layout bounds refresh is incremental: after a dirty layout, `UpdateBounds`
  visits only the dirty spine and children whose absolute bounds changed,
  skipping clean subtrees; `Widget::LastLayoutStats()` reports `visited` and
  `skipped_subtrees`. Taitank's own `DoLayout` still ends with a full-tree
  `ConvertLayoutResult()` pass, so total layout time retains a thirdparty
  clean-subtree term; Lume's bounds refresh is independent of clean subtree size.

### 6.3 Callback and resource lifetime

- Callbacks are snapshotted before invocation, and the widget is pinned for
  the duration of the call (`weak_from_this().lock()`), so a callback may
  replace itself, remove the widget, or drop the last external reference
  without invalidating the rest of the call. This includes
  `AnimationController::on_update_`: the update callable is copied to a local
  before it runs, so clearing or replacing it from inside itself is safe.
- `TextField::on_changed` and `on_submit` receive a view into an owned snapshot
  of the pre-edit text; `SetText` from inside the callback cannot invalidate
  its argument. The view is only valid for that invocation.
- `WidgetTree::DispatchPointer` builds and pins the full shared-ownership
  ancestor chain before any callback runs. `DispatchKey` pins the focused
  widget. Tree state (capture, click target, focus) is cleared before cancel
  hooks run, and no tree member is touched after a callback.
- `Widget` destructors notify the owning tree; subtree detach/hide/destroy
  clears routing state that would otherwise dangle.
- The UI thread never owns a Tgfx object. Text and font paths are copied into
  the `Frame` text arena while recording, so the render thread does not depend
  on widget string lifetime; the in-flight guard in section 7 protects the
  arena until replay finishes.

## 7. Frame pipeline

A frame has ordered phases on the UI thread, then replay and publish on the
render thread.

### 7.1 UI thread

1. **Drain** - pop engine events until empty. Apply resize, pointer, and key
   events. Coalesce consecutive pointer moves so at most one move per pointer is
   applied per drain; flush a pending move before down/up so ordering is kept.
   Down/up and resize request a frame; a move requests one only when a handler
   consumed it or the scene generation changed, so hovering over a static
   non-hoverable tree does not force a full frame; a stock Button's hover
   enter/leave does. Hover applies only to uncaptured mouse (pointer id 0)
   moves: the previous hit target receives `OnHoverEvent(false)` and the new
   one `OnHoverEvent(true)`. Pointer identity (`PointerEvent::pointer_id`) and
   per-pointer capture/click targets let multiple pointers act independently.
   `kError` is logged and stops the loop
   (exit code 1); `kStopped` stops the loop.
2. **Tick animations** - `AnimationScheduler::Tick(delta)` advances running
   controllers and reports whether any advanced.
3. **Resume** - `CoroutineScheduler::BeginFrame(timestamp)` then
   `RunReady(256)`. Coroutines may mark widgets dirty or call `SetState`; they
   may not build, lay out, paint, or touch Tgfx.
4. **Build** - `WidgetTree::Build()` runs one scheduled rebuild pass. This
   happens before scene sampling so a `SetState` from this tick is visible to
   the paint decision immediately.
5. **Sample and decide** - read `GlobalSceneGeneration()`. `FrameGovernor`
   paints when the first frame is pending, a frame was requested (input,
   resize, or explicit request), an animation advanced, a coroutine was
   resumed, or the scene generation differs from the last painted generation.
   Otherwise the loop records a skipped frame and waits for the next deadline.
6. **Layout** - `root->Layout(viewport)`. `Widget::Layout` takes an O(1) fast
   path when the tree is clean and the viewport is unchanged; otherwise it runs
   Taitank from the root and refreshes absolute bounds down the tree. A dirty
   mutation propagates through `parent_raw_` to the root.
7. **Paint** - `Frame::BeginPass(command_budget)` then a `PaintContext` and
   `root->PaintTree(context)`. Text and font paths are copied into the frame's
   grow-on-demand text arena: it starts at 4 KiB, may grow during the pass
   (geometrically, up to `Frame::text_arena_limit`, default
   `Frame::kTextArenaCap` = 16 MiB), and each growth copies the used prefix and
   re-points earlier text commands' views. `DrawText` admits `font_path` + text
   as one unit: when the arena limit or the command budget refuses the run, no
   bytes are copied, the run is dropped whole, `dropped_text_bytes` counts all
   text + font_path bytes, and a budget refusal also increments
   `dropped_commands`. The loop logs the first frame with drops and then at most
   one warning per 60 dropped frames (`DropWarningLimiter`); clean frames do not
   log or advance the interval. `Application::DroppedCommands()`,
   `DroppedTextBytes()`, and `DropWarnings()` expose cumulative counts.
8. **Submit** - `MarkInFlight()` then `RenderThread::Submit(frame)`. If the
   command ring is full or the engine is stopping, the submit fails; the loop
   calls `MarkPresented()`, pumps the main loop, yields, and retries on the next
   tick without allocating a new frame.
9. **Wait** - wait for the render thread to finish replaying and submitting
   frame N and return ownership. This is a replay/GPU-submit barrier, not a
   display vsync fence. Poll `WaitFrame` in 8 ms slices and pump the platform
   main loop between slices. The deadline is `Config::present_timeout_ms`
   (default 5000 ms; 0 = no deadline, still leaving the loop if the render
   thread stops). If the render thread has stopped, leave the loop. If the
   deadline expires while it is alive, log whether it began the frame
   (`HasStartedFrame`: replay/driver stall) or never began it (queue/thread
   stall), stop the loop, and set exit code 1; the submitted frame stays in
   flight and is never replaced or queued again. Teardown calls
   `RenderThread::Stop()`/`Wait()`; `Wait()` is unbounded (see 7.2). A failed
   `Submit` is separate backpressure (ring full or engine stopping): release the
   in-flight claim and retry next tick without consuming the presentation
   deadline. After a completed frame, drain events and wait for the next
   deadline.

At startup, `Run` validates configuration and the root, creates the render
thread, loads font metrics, mounts the root in the widget tree, builds once so a
stateful root contributes its child, sets the root size from the window
configuration, and lays out once before entering the loop. The first loop frame
is forced.

### 7.2 Render thread

1. **Poll** - pump the native message loop, coalesce runs of pointer moves to the
   latest position, publish pointer/key events and resize changes.
2. **Acquire** - pop a submitted `Frame` from the command ring. If none is
   ready, wait up to 16 ms on `frame_submitted` so the native message loop and
   resize events stay responsive.
3. **Replay** - call the plain function `RenderFrame(window, frame)`: begin the
   frame, replay each `RenderCommand`, and end/present the frame. This is not a
   coroutine task.
4. **Publish** - call `frame->MarkPresented()` before releasing
   `frame_presented`, so the UI thread's next `BeginPass` cannot race the
   in-flight marker. Then release the semaphore and push an advisory
   `FramePresented` event.

Completion means replay + `EndFrame` submit finished (`EndFrame` flushes and
submits GPU work without waiting for on-screen presentation). `WaitFrame`
compares the submitted and completed counters, so an already-completed frame
returns true while a Stop/fault semaphore release never counts as a completed
frame. `RenderThread::Wait()` is unbounded by contract: no timeout, no
cancellation, no in-process escape. `Stop()` only sets the stop flag and
releases the frame semaphores; it cannot interrupt a render thread blocked
inside a native window or graphics-driver call (hung swap, fence, or GPU
submit). If the render thread never returns, `Wait()` (and the join, the
destructor, and `Application::Run` teardown) blocks indefinitely; a truly
wedged driver needs process termination or an external watchdog.

On exit, the render thread applies `kStop` if running, drains queued frames
without presenting them, closes the native window, applies `kFinish`, logs
dropped droppable events, clears `Running()`, and publishes `kStopped`.

### 7.3 Frame storage and the in-flight guard

The UI thread owns one `Frame` and reuses it after presentation. Because at
most one frame is in flight, the steady-state frame path does not allocate
command storage or a text arena after warm-up.

- `Frame::BeginPass` clears commands and text state, reserves a small command
  floor within the configured budget, and grows the text arena to the last
  pass's high-water mark. During a pass the arena grows on demand; `GrowArena`
  copies the used prefix and repairs recorded text views. A text run refused by
  the arena limit or command budget is dropped atomically and fully counted in
  `dropped_text_bytes` (plus `dropped_commands` for a budget refusal), so no
  font_path prefix is stranded. `Frame::kTextArenaCap` is 16 MiB: payload over
  that in one frame is still dropped (bounded memory).
  `Frame::kCommandBudgetDefault` is `Config::kDefaultCommandBudget` (16384), the
  single source of truth. A missed presentation deadline is still fatal (exit
  1), but a renderer slower than the old 256 ms default is allowed up to
  `Config::present_timeout_ms` (default 5000 ms; 0 = no deadline).
- `frame->in_flight` is the ownership marker. `MarkInFlight` asserts the frame
  is reusable; the render thread calls `MarkPresented` when replay finishes.
  `BeginPass` and `PaintContext` refuse to touch an in-flight frame and count a
  `reuse_violations` entry instead. Debug builds also assert the invariant.
- `RenderCommand::text` and `font_path` are views into the frame's own
  `text_arena`; the frame owns the bytes for the whole replay. `MarkInFlight`
  protects them until `MarkPresented`.
- There are no frame slots and no multi-frame pipelining. The command ring
  transports `std::shared_ptr<Frame>` for ownership clarity, and the UI keeps
  only one frame outstanding. A missed presentation is fatal, not a deferred
  retry.

## 8. Engine state machine

`EngineState` is owned by the render thread and published atomically.

```
Created
  | Start
  v
Initializing --SurfaceReady--> Running
  |                              |  ^
  | Fault                        |  | Resume
  v                              v  | Suspend
Failed <--------------------- Suspended
  |                              |
  | Stop                         | Stop
  v                              v
Stopped <--------------------- Stopping
```

States and allowed commands:

| State | Accepts | Rejects |
|---|---|---|
| Created | Start, Stop | Frame, Resize |
| Initializing | Stop, SurfaceReady, Fault | Frame, Resize |
| Running | Frame, Resize, Suspend, Stop, Fault | Start |
| Suspended | Resume, Resize, Stop | Frame |
| Stopping | Finish | Frame, Resize |
| Stopped | (terminal) | everything |
| Failed | Stop | Frame, Resize |

The render thread publishes frame, input, error, and stopped events through the
event channel. Rejected commands are logged with the command and current state;
they never assert in release builds. Frame submission itself is checked directly
against `Running` in `RenderThread::Submit`.

Shutdown does not special-case only `Running`: `BeginShutdown` sends `kStop`
from every non-terminal state that is not already stopping (`Created` goes
directly to `Stopped`; `Initializing`, `Running`, and `Suspended` go to
`Stopping`), and `FinishShutdown` sends `kFinish` from `Stopping`. Terminal
states stay terminal (`Failed` remains failed). `RenderThread::Impl::Run` calls
these helpers before and after closing the window so a suspended or
mid-initialization engine still reaches a defined final state.

### Semaphore protocol

There are two frame semaphores:

- `frame_submitted`: released by the UI thread after pushing a frame; acquired
  by the render thread when the command ring is empty.
- `frame_presented`: released by the render thread after presenting a frame;
  acquired (with timeout) by the UI thread while waiting for the current frame.

The render loop is:

```
while state != Stopped and not stop:
    pump native messages
    poll input and resize
    if command_queue.try_pop(frame):
        RenderFrame(window, *frame)
        frame->MarkPresented()
        frame_presented.release()
        publish FramePresented
        continue
    frame_submitted.try_acquire_for(16ms)
```

The UI loop is:

```
while render_running and not stop:
    drain events
    tick animations and resume coroutines
    widget_tree.Build()
    if not frame_governor.ShouldPaint(...):
        wait for next frame deadline
        continue
    layout, paint into the single Frame
    frame.MarkInFlight()
    if not submit(frame):
        frame.MarkPresented()
        retry next tick
    wait up to 32 x 8ms for frame_presented (pump main thread)
    if not presented and render_running:
        fatal presentation timeout; exit code 1
```

A semaphore release is a hint, not a counted event. The consumer drains its
queue after every wake, so extra releases cause at most one extra loop
iteration. The semaphores never carry data and never order payloads; the SPSC
channels do that.

### Shutdown

1. The UI loop stops submitting, unmounts the `WidgetTree` (cancelling any
   pointer gesture and clearing focus/click/capture), calls `Stop` on the
   render thread, and waits for it while pumping the platform main loop.
2. The render thread stops, discards queued frames, closes the native window in
   the order from section 5, and publishes `Stopped`.
3. The UI thread joins the render thread and drains remaining terminal events,
   including a final `Error` or `Stopped`; then it evaluates the exit code.
4. Queues and the frame are destroyed only after the join. A frame is never
   touched by both threads at once.

`Application::Run` returns a nonzero exit code for: a re-entrant call, an
invalid configuration, a null root, window creation failure, a fatal
presentation timeout, or an engine `Error` event. Droppable event loss (pointer
moves and frame notices) is logged as a warning and does not by itself fail the
run.

## 9. SPSC queues and backpressure

`SpscRingQueue<T, Capacity>` is a compile-time-capacity, lock-free single
producer/single consumer ring.

- Capacity is a power of two; index wrapping is a mask.
- Head and tail are monotonically increasing counters, so a full queue uses all
  slots.
- Producer and consumer cache the opposite index in their own cache line. This
  removes most cross-core loads from the push/pop fast path.
- `TryPush` and `TryPop` are the only operations on the frame path. They never
  allocate and never block. They are conditionally `noexcept` on the operation
  they perform: a throwing copy/move propagates out of a throwing `T` while
  leaving the slot unconstructed or untouched, and queue indices do not
  advance on failure. Existing nothrow types remain noexcept.
- Each direction has its own queue; there is no bidirectional queue.

Channels:

- **Command ring** (UI -> render): `shared_ptr<Frame>`, capacity
  `Config::command_capacity` (default 64). When full, `Submit` fails; the UI
  keeps the frame and retries on the next tick.
- **Control events** (render -> UI): down/up pointer events, key events, resize,
  error, and stopped; capacity `Config::event_capacity` (default 256). Overflow
  faults the engine and the UI receives one synthesized `kError`.
- **Droppable events** (render -> UI): pointer moves and `FramePresented`
  notices; fixed capacity 32. The newest event is dropped and counted; these
  never displace a control event.

- `Config::command_capacity` is the number of frame references the command ring
  can hold. The UI still keeps at most one frame in flight, so this bounds the
  hand-off, not pipelining. The runtime flag is `render_queue_capacity`.
- `Config::event_capacity` is the control ring capacity (command-line flag
  `event_queue_capacity`). It is validated to be at least 16.
- The two event rings share one global sequence number. The consumer stages one
  event from each ring and yields the lower sequence first, so a later move can
  never overtake an earlier control event.
- Control-event overflow is not a drop: `EngineEventChannel::Push` returns
  false, the render thread transitions to `Failed` and stops, and `Pop` yields a
  synthesized `kError` with message `engine control event queue overflow`
  after the already-queued events drain.
- Pointer moves and frame-presented notices are advisory. A full droppable ring
  loses the newest event and increments `DroppedEvents()`; the semaphore is the
  authoritative presentation signal. `Application::Run` logs the dropped count
  at exit.
- Command budget (`Config::command_budget`, default `Config::kDefaultCommandBudget`
  = 16384, command-line flag `command_budget`) is a per-frame recording limit,
  not a queue capacity. The text arena grows on demand up to
  `Frame::text_arena_limit` (default 16 MiB) and text is no longer permanently
  dropped at the old 64 KiB cap. Runs refused by the arena limit or budget are
  dropped atomically and fully counted in `dropped_text_bytes` (plus
  `dropped_commands` for a budget refusal); the loop logs the first dropped
  frame and at most one warning per 60 dropped frames.

## 10. Render command stream

Commands are fixed-size records. Variable text lives in the frame's text arena
and is referenced by `std::string_view`; the frame owns those bytes for the
entire replay.

Current command set:

- `Rect`
- `RRect`
- `Text`
- `Save`
- `Restore`
- `ClipRect`

Rules:

- `PaintContext` owns the recording budget and bounds. `DrawRect`, `DrawRRect`,
  `DrawText`, `Save`, `Restore`, and `ClipRect` append fully initialized
  commands; a command past the effective limit is dropped and counted.
- Text is copied into the frame text arena before recording; an arena overflow
  drops that text command atomically and counts the full text + font_path bytes.
  The command is self-contained in the frame and is not re-read from widgets
  once recorded.
- Opacity is baked into the recorded color alpha; there is no separate opacity
  command. `PaintContext::Visible` culls rects fully outside the viewport.
- `Widget::PaintTree` emits `Save` / `ClipRect(Bounds())` / `Restore` for a
  widget with `SetClipToBounds(true)` (paint-only, opt-in; `Button` enables it
  by default). Nested clipped widgets emit nested save/clip pairs; descendants
  wholly outside an inherited clip record no commands. `ClipRect` intersects
  the backend clip stack at replay.
- `Widget::HitTestSelf()` lets a widget opt out of being the hit target while
  keeping children eligible; `Button` returns `HasOnClick()`, so a callback-less
  button is disabled and lets a clickable ancestor or sibling receive the
  gesture. It never captures the pointer or consumes down/up.
- `Save`/`Restore`/`ClipRect` are replayed in order by the embedder; the
  renderer does not recompute layout or call back into the framework.
- There is no transform, image, path, or draw-line command in this revision,
  and no unsupported-command skip counter; the command enum contains only the
  cases the renderer implements. The planned command set is listed in section
  19.

## 11. Layout

Taitank is wrapped by `lume.layout`; Taitank headers never appear in public
Lume headers.

- Each `Widget` owns one `LayoutNode`. The widget root's node is the Taitank
  root used by `Widget::Layout`; there is no separate layout-tree owner.
- Styles are diffed. `Widget` caches the last values applied to Taitank, so
  re-setting an equal value is a no-op and does not dirty layout or paint.
  `MarkNeedsLayout` marks the Taitank node dirty, sets the widget's layout flag,
  advances the scene generation, and propagates through the weak/raw parent
  chain to the root.
- `Widget::Layout(width, height)` calls `AdoptChildren` (cached after the first
  pass), returns immediately when the tree is clean and the viewport is
  unchanged, otherwise runs Taitank from the root and refreshes absolute
  rects/bounds for every widget in the tree. Taitank reuses clean subtrees; the
  bounds refresh still walks the tree.
- Text content and font size feed the measure function and therefore mark
  layout dirty on `Text`. `Button` and `TextField` paint their labels at a fixed
  layout height, so their font-size changes invalidate paint only; `TextField`
  also resets its cached caret width.
- The measure callback uses `FontMetrics`; a missing or invalid font falls back
  to a deterministic metric so layout stays finite. Font sizes are validated
  before conversion (section 13).
- Layout results are written into absolute `Bounds` rects and read by paint and
  hit testing. The unchanged-tree paths (`Widget::Layout` fast path and
  `PaintTree` into a reused `Frame`) do not allocate; a dirty relayout may
  allocate inside Taitank for flex lines and is tracked separately.

### Coordinate units and DPI

Widget, layout, pointer-as-dispatched, and font-size units are **logical DIPs**
(96 DPI units). The widget and layout layers contain no implicit DPI scale:
`Widget::Layout`, Taitank, `Bounds()`, paint records, and hit testing use the
logical numbers they are given. The embedder converts between logical DIPs and
physical device pixels at the window boundary:

- `Config::window_width/window_height` are logical DIPs. A 1280x720 request
  lays out as 1280x720 logical units and opens a physical client area of
  `round(1280 * DpiScale()) x round(720 * DpiScale())`: 1280x720 at 100%,
  1920x1080 at 150%, 2560x1440 at 200%.
- `PlatformWindow` (private adapter interface) takes logical DIPs in
  `Create(width, height, title)`, reports the physical client area through
  `Width()/Height()`, and exposes `DpiScale()` = physical device pixels per
  logical DIP (1.0 = 96 DPI). Adapters without DPI scaling keep the default 1.0,
  so Linux/X11 and (currently) macOS dimensions are physical pixels.
- On Windows the adapter opts into per-monitor DPI awareness v2, derives the
  scale from `GetDpiForWindow()/96`, sizes the window with
  `AdjustWindowRectExForDpi`, and handles `WM_DPICHANGED`: it updates the scale
  and adopts the OS-suggested outer rectangle with `SetWindowPos`. These DPI
  APIs are loaded dynamically with a system-DPI fallback for older Windows.
- `NativeWindow` owns the conversions. `Create` takes logical DIPs;
  `Width()/Height()` are physical pixels (render target size); `DpiScale()` is
  the current factor; `LogicalWidth()/LogicalHeight()` are physical size divided
  by `DpiScale()`. `PollEvents` receives raw pointers in physical client pixels
  and divides by `DpiScale()` so widgets receive logical DIPs. `BeginFrame`
  clears the physical surface and applies one canvas scale of `DpiScale()`; all
  `Draw*`, `ClipRect`, and `font_size` values are logical DIPs, and Tgfx
  transforms them (including text blobs shaped at the logical font size) to
  physical pixels. `EndFrame` restores the canvas with `restoreToCount`, which
  also discards an unbalanced save left by a paint pass.
- `RenderThread` initializes `ViewportWidth()/ViewportHeight()` (logical DIPs)
  and `DpiScale()` before `Start()` returns. It publishes
  `EngineEventType::kResize` whenever the physical client size or the DPI scale
  changes. `EngineEvent::width/height` are logical DIPs and
  `EngineEvent::dpi_scale` is the physical/logical factor at that resize; a
  scale change with an unchanged logical size still publishes `kResize` and
  repaints. Minimized/zero-sized clients publish nothing.
- `Application` sets the initial root size from the render thread's actual
  logical viewport (so OS work-area clamping or an unusual monitor DPI is
  reflected before the first layout) and from each `kResize` event, and exposes
  the current factor as `Application::DpiScale()`. User code does not multiply
  coordinates by it; it is read-only information for telemetry or asset
  selection.
- `FontMetrics::Measure` interprets `font_size` as a logical DIP size
  (`FT_Set_Pixel_Sizes` at the logical size); the embedder shapes Tgfx fonts at
  that same logical size and the canvas scale renders them at physical
  resolution. Valid font sizes stay finite and within `[1, 4096]`.

Tests: `tests/test_coordinate_units.cpp` checks the widget/layout/hit-test
logical space; `tests/test_dpi_scaling.cpp` drives the fake-platform seam at
1.0, 1.5, and 2.0 and covers logical Create to physical size, pointer
physical-to-logical mapping, runtime DPI/size changes, RenderThread initial
viewport/scale plus `kResize`, Application layout, OS-clamp viewport correction,
runtime relayout, DPI-only repaint, and an end-to-end scaled click.

Known limitation: macOS still reports backing pixels with an effective scale of
1.0, so Retina logical-point scaling is a follow-up; Linux/X11 remains 1.0.

## 12. Coroutines and animation lifetime

The coroutine model is described in [coroutines.md](coroutines.md). The
invariants are:

- Coroutines run on the UI thread only.
- `Task<T>` is lazy and move-only. A default-constructed `Task` has no frame and
  awaiting it completes immediately with a default value. Awaiting a
  moved-from/released/consumed task or a moved-from awaiter increments
  `PromiseBase::AwaitViolations()` and returns `T{}` (or completes for
  `Task<void>`) instead of silently folding into the normal path.
- Invalid scheduler resumes (wrong wake-up state, another scheduler's
  `RunReady`, null handle/owner) increment
  `CoroutineScheduler::ResumeViolations()` and never mutate wait lists, so a
  release build (NDEBUG) cannot silently hang or corrupt the queue.
- The scheduler is intrusive and allocation-free after warm-up for ready,
  frame, timer, and external waiters.
- `co_await NextFrame()` is the only way a coroutine observes a frame.
- Animations use one controller per animation, ticked by
  `AnimationScheduler`, not one coroutine per frame.
- Gesture recognizers are state machines; coroutines would be used only for
  high-level gesture sequences (the gesture awaiter is planned).
- No coroutine may block, take a lock, or touch Tgfx.

Lifetime rules pinned down in v0.1.6 that tests cover:

- `AnimationController::Start` starts a new run on a terminal controller.
  `Stop` is a terminal cancel: it marks the controller finished/cancelled,
  wakes every waiter once, skips the completion callback, and lets
  `AnimationScheduler` remove it on the next tick. `AnimationController::Wait`
  returns immediately when the controller is already terminal.
- `AnimationScheduler` snapshots controllers before ticking so callbacks may
  mutate the scheduler, and its destructor (and `Clear`) cancels and wakes
  retained controllers.
- Waiters record a weak scheduler lifetime token. Destroying a
  `CoroutineScheduler` detaches external waiters and destroys pending detached
  roots before any frame is destroyed, so a retained controller cannot resume a
  dead promise.
- `Task` awaiters and scheduler teardown are covered for scheduler destruction,
  default/moved-from tasks, and terminal `Stop` in `tests/test_animation_lifetime.cpp`,
  `tests/test_task.cpp`, and `tests/test_coroutine.cpp`.

## 13. Text and fonts

v0.1 supports UTF-8 text runs with single-line measurement and simple
left-to-right shaping. The interfaces are shaped so HarfBuzz and a full font
fallback chain can be added without changing the widget API.

- The UI thread measures with `FontMetrics` (FreeType). It never shapes or
  touches Tgfx. The render thread owns `tgfx::Typeface` and `tgfx::Font`
  objects and draws text runs. In this Tgfx revision `TextBlob::MakeFrom` maps
  code points 1:1 without HarfBuzz/kerning/ligatures, so `FontMetrics` mirrors
  that advance model (`FT_Set_Char_Size` at 72 DPI, the same load flags,
  per-code-point advances, `size/2` for unmapped code points, UTF-8 tail
  handling, and face-ratio line metrics). The metrics cache key uses the full
  float bits of the pixel size rather than a truncated integer. If Tgfx later
  enables HarfBuzz shaping, `FontMetrics` must adopt the same shaper.
- `Text` accepts an optional font path at construction or through
  `SetFontPath`; an empty path selects the window's default face. `Button` and
  `TextField` use the default face.
- `FontMetrics` caches faces per path and metrics per `(face, pixel size,
  text)`. An explicit font path is loaded and cached on demand and never changes
  the default face. A failed path is remembered and falls back to the default
  face (or deterministic fallback metrics when no default exists).
- The metrics cache is bounded: 4096 entries, 128 KiB of retained key bytes, and
  at most 4096 text bytes per entry. Overflow evicts older entries incrementally
  (two-generation probation/protected with a small ghost history) until both the
  entry and byte limits hold; hot entries survive a rotating extra label. A
  text run longer than the limit is measured without being cached.
- The embedder caches one typeface per requested path, including failed paths,
  and shaped `TextBlob`s keyed by resolved typeface key, pixel size, and text.
  The blob cache is bounded by 256 entries, 128 KiB of key bytes, and 4096 text
  bytes per run; long runs are shaped but not retained. The typeface cache and
  blob cache are cleared when the window closes.
- Font sizes are logical DIPs (96 DPI units). A valid size is finite and within
  `[1, 4096]`; invalid sizes are rejected before any float-to-integer
  conversion, use deterministic fallback metrics in layout, and are neither
  cached nor shaped/drawn by the embedder.
- `Application::Run` calls `FontMetrics::Load(config.font_path)` once. If no
  face loads, it logs a warning and layout continues with fallback metrics.
- `Text` converts its content into the frame text arena when painting; the
  embedder shapes and caches by font path and size. There is no fallback chain
  and no bidirectional shaping in this revision.

## 14. Error handling

- Framework APIs report failure through return values rather than exceptions:
  `CreateConfig` returns `nullptr`, `ConfigError`/`ValidateConfig` report config
  problems, `RenderThread::Start`/`Submit` and `LayoutNode::InsertChild` return
  `bool`, and `Application::Run` returns a nonzero exit code. `SpscRingQueue`
  throws `std::invalid_argument` only when asked for an invalid capacity; the
  configured capacities are validated before a queue is constructed.
- `Task` promises terminate on an unhandled exception. Code that can fail across
  a coroutine boundary should return a status value rather than throw.
- A fault (for example a control-event overflow or a failed start) moves the
  engine to `Failed`, surfaces an `Error` event, and stops accepting frames. It
  does not call `std::abort` in release builds.
- Debug builds use `assert` for invariants (frame reuse, scheduler
  re-entrancy, waiter states, and coroutine frame size classes). Release builds
  rely on counters and fail closed: skip the command, drop the frame, count the
  reuse violation, or stop the run rather than corrupt state.
- Configuration is validated at two boundaries: `CreateConfig` rejects invalid
  command-line values and returns null; `ValidateConfig` checks a directly constructed
  `Config`. `Application::Run` validates its config and root and returns 1 on
  failure.
- A presentation timeout is a fatal error, not a deferred frame. The UI stops
  and returns 1; it never allocates a replacement frame for a frame the render
  thread may still own.
- Command-budget overflow, text-arena overflow, and droppable-event loss are
  counted and logged. Control-event overflow faults the engine and is surfaced
  as a synthesized `Error`.
- In-flight frame reuse fails closed: `BeginPass`/`PaintContext` count a
  violation and leave the previous pass intact instead of racing the render
  thread.

## 15. Public API sketch

```cpp
namespace lume {

struct Config {
  std::string window_title{"Lume"};
  std::uint32_t window_width{1280};
  std::uint32_t window_height{720};
  std::uint32_t target_fps{60};
  std::uint32_t max_frames{0};
  std::size_t command_capacity{64};   // render queue capacity (CLI flag)
  static constexpr std::size_t kDefaultCommandBudget = 16 * 1024;
  std::size_t command_budget{kDefaultCommandBudget};
  std::size_t event_capacity{256};
  static constexpr std::uint32_t kDefaultPresentTimeoutMs = 5000;
  std::uint32_t present_timeout_ms{kDefaultPresentTimeoutMs};  // 0 = unlimited
  std::string font_path;
};

auto CreateConfig(int* argc, char*** argv) -> std::shared_ptr<Config>;
auto ConfigError(const Config& config) noexcept -> std::string_view;
auto ValidateConfig(const Config& config) noexcept -> bool;

class Application {
 public:
  explicit Application(std::shared_ptr<const Config> config = nullptr);
  ~Application();

  Application(const Application&) = delete;
  Application& operator=(const Application&) = delete;

  // Blocks the calling thread. The calling thread becomes the UI thread.
  // Returns nonzero on invalid input, engine error, or presentation timeout.
  auto Run(std::shared_ptr<Widget> root) -> int;
  void AddAnimation(std::shared_ptr<AnimationController> controller);
  void Schedule(Task<void> task);
  void Stop();
};

}  // namespace lume
```

Runtime flags, parsed by `mcpplibs.cmdline`, are `target_fps`, `max_frames`,
`render_queue_capacity`, `command_budget`, `event_queue_capacity`,
`present_timeout_ms` (default 5000 ms, 0 = no deadline, max 600000), and
`font_path`. Window identity and
size are set by application code on the mutable `Config` returned by
`CreateConfig`; they are not command-line flags.

Widgets are mutable nodes with a strong child / weak parent tree. A
`WidgetTree` owns focus, click target, capture, and dispatch for one mounted
root; `Application` owns one internally. `Widget::Options` is a reusable value
configuration and `Build()` factories construct concrete widgets. The state
layer (`StatelessWidget`, `StatefulWidget`, `State<W>`) builds one child per
widget and schedules rebuilds through `SetState`; see [widgets.md](widgets.md).

```cpp
using lume::Widget::Options;

auto root = lume::Column::Build(
    Options().WithPadding(16.0F).WithChildren(lume::Children(
        lume::Text::Build(Options().WithText("Hello").WithFontSize(24.0F)),
        lume::Button::Build(Options().WithLabel("OK").WithOnClick([] { /* ... */ })))));

auto app = lume::Application(config);
return app.Run(root);
```

## 16. Build, packaging, and thirdparty

- The package is built by mcpp: `mcpp build`, `mcpp test`. The benchmark gate is
  `scripts/bench.sh` (`mcpp test --profile release`).
- Tgfx and its native dependencies are built once by
  `scripts/build-thirdparty.sh` into `thirdparty/_install` (default; there is
  no per-triple suffix). Separate trees are selected with `LUME_BUILD_DIR` and
  `LUME_INSTALL_DIR`, and the backend with `LUME_BACKEND`. The release archive
  carries two install trees: `thirdparty/_install` for Linux OpenGL and
  `thirdparty/_install-windows` for Windows MinGW OpenGL.
- `build.mcpp` locates the thirdparty root with this order:
  1. `LUME_THIRDPARTY_DIR` (absolute path),
  2. the parent directory of the package when the package is nested at
     `<project>/thirdparty/Lume` and that parent contains `tgfx/include`,
  3. `<package>/thirdparty` (standalone Lume development).
- The install prefix is `LUME_INSTALL_DIR` when set. Otherwise, on Windows,
  `build.mcpp` uses `<thirdparty>/_install-windows` when it exists and falls
  back to `<thirdparty>/_install`; on other platforms it uses
  `<thirdparty>/_install`. An explicit `LUME_INSTALL_DIR` overrides the Windows
  `_install-windows` selection. If `<install>/lib` is missing, `build.mcpp` exits
  nonzero with an error naming the missing tree, how to build it, and the
  `LUME_INSTALL_DIR`/`LUME_THIRDPARTY_DIR` overrides. The backend is read from
  `<install>/lume_backend.txt` in the selected tree; an absent or empty marker
  means OpenGL, while an unknown non-empty marker is an error naming the allowed
  values (`opengl`, `vulkan`, `d3d12`, `metal`). `LUME_BACKEND` configures
  the native stack only.
- `build.mcpp` is modules-first: it imports `std`, the typed `mcpp` build API,
  and `mcpplibs.os` (`import std; import mcpp; import mcpplibs.os;`) instead of
  C headers and raw `mcpp:` directive strings. Platform selection uses the
  compile-time constants `mcpplibs::os::is_windows`, `is_linux`, and `is_macos`;
  `LUME_*` overrides are read with `mcpplibs::os::env::get`, and the project
  root comes from `mcpp::manifest_dir()`. Because selection follows the target
  platform, cross-compilation picks the target's install tree and link set
  rather than the host's. `mcpplibs.os` 0.4.14 reaches openkal 0.27.1, which
  requires mcpp >= 2026.12.13.1; the project pins mcpp 2026.12.18.1.
  mcpp 2026.12.18.1 evaluates `cfg(env = "msvc")` as true on Windows when no
  explicit target is passed, so openkal-windows 0.24.1's
  `[target.'cfg(all(windows, not(env = "msvc")))'.build] ldflags` do not reach
  the build-program link. `tools/mcpp-os-link` is a build-only, unimported
  dependency whose manifest supplies those Windows link libraries and
  `-Wl,--allow-multiple-definition` to that link; remove it once the mcpp pin no
  longer needs the workaround.
- Taitank sources are compiled directly into the Lume library: `build.mcpp`
  uses `<thirdparty>/taitank/src` when present, else `<package>/taitank-src`
  (the release archive layout).
- `build.mcpp` compiles exactly one window adapter (`platform/win32.cpp`,
  `platform/linux.cpp`, or `platform/macos_bridge.cpp` plus
  `platform/macos.mm`; `platform/stub.cpp` elsewhere) and appends the platform
  link libraries.
- `build.mcpp` emits private include directories and link libraries. It never
  emits a public include directory: Tgfx is an implementation detail.
- The user-facing layout is:

```
my_app/
  mcpp.toml
  src/
  thirdparty/
    Lume/        <- this repository
    tgfx/        <- submodule or sibling checkout
    taitank/
    freetype/
```

Lume must be usable when it is the only directory under `thirdparty`, so the
resolver falls back to its own `thirdparty`. The bootstrap script initializes
submodules in the parent repository when Lume is nested; see
`scripts/bootstrap.sh`.

### Scripts and gates

All scripts are bash; `scripts/emit-xpkg.py` is the one Python helper. The
checked-in scripts are:

- Build: `bootstrap.sh`, `build-thirdparty.sh`, `fetch-backend-deps.sh`,
  `build.sh`, `test.sh`, `bench.sh`.
- Lint and metadata: `format.sh`, `check-ascii.sh`, `tidy.sh`,
  `check-version.sh`.
- Packaging: `check-package.sh`, `package-release.sh`, `emit-xpkg.py`,
  `check-sandbox.sh`.

Coverage:

- `format.sh` checks/format tracked `*.cppm`, `*.cpp`, `*.h`, `*.hpp`, `*.mm`,
  and `*.mcpp` outside `thirdparty/`. This includes `build.mcpp` and
  `platform/macos.mm`.
- `check-ascii.sh` checks tracked `*.cppm`, `*.cpp`, `*.h`, `*.hpp`, `*.mm`,
  `*.m`, `*.mcpp`, `*.py`, `*.sh`, `*.toml`, `*.md`, `*.txt`, `*.yml`, and
  `*.yaml` outside `thirdparty/` and `LICENSE`. It covers documentation and CI
  files as well as source.
- `tidy.sh` discovers every tracked `*.cpp`/`*.cppm` and requires each to be
  linted or matched by a documented exclusion. `platform/macos.mm` (Objective-
  C++) and `platform/win32.cpp` (Windows SDK headers) are documented exclusions;
  `platform/linux.cpp` is linted when the X11/EGL/GLES headers are available.
  With `LUME_TIDY_DIFF_BASE`, it maps a committed diff to affected TUs:
  `src/**` -> library unity TU, `tests/<name>.cpp` -> that test TU, linted
  `platform/*.cpp` -> its adapter TU. Shared headers, tidy tooling, workflows,
  and thirdparty changes fall back to the full set; no linted TU prints a skip.
  `LUME_TIDY_DRY_RUN=1` prints the selection; PR CI is differential, while main
  pushes, tags, manual dispatch, CD preflight, and the nightly schedule run the
  full set.
- `check-version.sh` verifies that `mcpp.toml`, `kLumeVersion` in
  `src/config/config.cppm`, the release-notes heading, the top `CHANGELOG.md`
  section, and the README current-release link all carry the same version.
- `check-package.sh` fails closed; see [packaging.md](packaging.md).
- `check-sandbox.sh` consumes the published `weiwei201906.lume@<version>` in a
  fresh isolated `MCPP_HOME`: it asserts `mcpp self env` paths stay in the
  sandbox, runs `mcpp self doctor` for home consistency, verifies the public
  descriptor and release asset SHA-256, installs GCC 16.2, and builds/runs a
  `mcpp new` consumer. A version absent from the public index is reported as
  SKIP, never a pass.
- One-off experiments are not committed.

CI jobs in `.github/workflows/ci.yml`:

- **lint** - `scripts/check.sh --fast` (version metadata, ASCII, formatting).
- **tidy** - two parallel shards (`LUME_TIDY_SHARD=0/2`, `1/2`) run
  `scripts/check.sh --tidy`: generated glog header, then `tidy.sh` with
  a bounded worker pool (`LUME_TIDY_JOBS=4` per shard) and the Linux adapter
  headers installed. Each shard uploads its per-TU logs; together they cover
  every translation unit. Pull requests set `LUME_TIDY_DIFF_BASE` to the base
  SHA and lint only affected TUs; pushes, `workflow_dispatch`, and the nightly
  schedule run the full set. A newer push/PR run for the same ref cancels the
  previous run; docs-only changes (`**.md`, `docs/**`, `LICENSE`, issue
  templates) are ignored by the workflow triggers. A nightly schedule
  (`17 3 * * *` UTC) keeps full tidy coverage.
- **build** - calls the reusable `.github/workflows/build.yml` matrix: Linux
  and Windows each obtain native thirdparty, build Lume, run tests and release
  benchmark budgets; Linux also runs `check-package.sh`. The Windows leg
  uploads its native install tree when CD requests it. Native thirdparty is
  normally fetched from the `native-rolling` prerelease after key, SHA-256,
  layout, and backend verification; the Actions cache is a guarded fallback and
  a source build is the final fallback. `.github/workflows/payloads.yml`
  rebuilds and publishes the Linux/Windows x64 OpenGL payloads plus Windows
  Vulkan/D3D12 payloads on relevant main pushes and manual dispatch
  (`native-<variant>.tar.zst`, `native-payloads.json`, `SHA256SUMS`); existing
  OpenGL assets and manifest keys are unchanged. Only its publish job has
  `contents: write`, and only main publishes. Native payloads change only when
  native scripts, thirdparty inputs, compiler/CMake versions, or submodule
  commits change, so ordinary PRs can reuse the rolling asset. CD's
  `backend-payloads` job builds the Windows Vulkan/D3D12 payloads for the
  release; `release` publishes the default combined OpenGL archive plus
  `-linux-x64-gl`, `-windows-x64-gl`, `-windows-x64-vulkan`, and
  `-windows-x64-d3d12` archives with `release-matrix.json` and `SHA256SUMS`.
  macOS and Linux Vulkan are excluded by design.
- **sandbox-consistency (linux, windows)** - post-merge public-package gate on
  pushes to main, `v*` tags, and `workflow_dispatch`: `check-sandbox.sh` in a
  fresh mcpp home. It is deliberately not part of PR CI or CD preflight, because
  the public release asset and index entry cannot exist before publication; a
  version not yet in the index reports SKIP.
- There is no macOS job. The macOS adapter is experimental and is not built in
  CI; see [backends.md](backends.md).

`.github/workflows/cd.yml` runs a `preflight` job on the release tag (version
check, ASCII, format, tidy via `check.sh --tidy`). A `build` job (needs
preflight) calls the same reusable Linux+Windows matrix, so a tag release is
gated on the Windows Lume build and tests as well as Linux; its Windows leg
uploads `lume-windows-payload` and Linux runs the package/consumer check. The
`release` job (needs preflight and build) downloads the Windows payload into
`thirdparty/_install-windows`, requires `docs/release-notes/v<version>.md`,
repacks the archive with both OpenGL payloads, emits the Form A descriptor,
checks the SHA-256, and publishes the namespaced assets. Details are in
[packaging.md](packaging.md).

## 17. Performance budgets

Measured on a 4-core desktop, release build. The widget benchmark tree has 10k
nodes and 40 levels of spine; the text benchmark measures a short ASCII line.
The table is the promise; `tests/bench_budget.h` restates each row.

| Path | Budget |
|---|---|
| SPSC push+pop, same core | <= 12 ns per pair |
| SPSC push+pop, cross core | <= 60 ns per pair |
| Frame encode (10k commands) | <= 0.6 ms |
| Taitank layout (5k nodes) | <= 1.2 ms |
| Widget leaf-dirty layout (10k nodes, 40 deep) | <= 5.0 ms |
| Widget idle layout | <= 100 ns per call |
| Widget PaintTree paint (10k nodes) | <= 0.6 ms per frame |
| Text measure (short ASCII line) | <= 500 ns |
| Coroutine resume | <= 25 ns per resume |
| Steady-state frame allocations | 0 |
| Command ring overflow | 0 in stress tests |
| UI thread wake-to-frame | <= 1.0 ms p99 |

Allocation rows:

| Path | Contract | Enforced by |
|---|---|---|
| Idle layout (unchanged tree) | 0 allocations | `test_bench_widget` |
| PaintTree into a reused Frame | 0 allocations | `test_bench_widget` |
| Idle layout + PaintTree (steady-state frame path) | 0 allocations | `test_bench_widget` |
| Frame encode + replay (10k commands) | 0 allocations | `test_bench_frame` |
| Coroutine warm resume | 0 allocations | `test_bench_coroutine` |
| Widget leaf-dirty layout | info only; Taitank rebuilds flex lines | `test_bench_widget` |

Steady-state means the unchanged-tree frame path: the idle layout fast path and
paint into a reused `Frame`. A dirty relayout is allowed to allocate inside
Taitank; its count is printed for tracking and is not a budget. The allocation
counts are comparable in both build profiles, so the zero-allocation checks
apply even in a dev build. An unavailable allocation counter is a failure, not
a pass: zero-allocation rows report pass only when the counter is active and
observed zero.

The frame encode, Taitank layout, coroutine resume, widget, and text rows are
enforced by `tests/test_bench_frame.cpp`, `tests/test_bench_layout.cpp`,
`tests/test_bench_coroutine.cpp`, `tests/test_bench_widget.cpp`, and
`tests/test_bench_text.cpp`. Each benchmark prints a stable `name=value` line
with the measured value, the documented budget, the gated budget, the CI margin
(5x, the top of the allowed 2-5x window), and a pass/fail status.

The table is a release-build claim, so `scripts/bench.sh` runs the benchmark
binaries with the mcpp release profile and fails when a measurement exceeds the
gated budget. A plain `mcpp test` builds the unoptimized dev profile: it still
runs and reports the benchmarks, but prints `status=unoptimized` instead of
failing, because -O0 timings are not comparable with release numbers. CI runs
both: `scripts/test.sh` for correctness and `scripts/bench.sh` for the gate.

`tests/bench_alloc.h` replaces the global allocation functions and counts
ordinary and array `new`. It is included in the frame, coroutine, and widget
benchmarks; over-aligned allocations are not counted. The SPSC and
wake-to-frame rows stay design targets measured on demand; the stress tests
remain correctness checks and do not assert timing.

## 18. Testing

Test binaries live under `tests/`. New tests and benchmarks use
`tests/test_support.h` (`LUME_CHECK`, `LUME_CHECK_EQ`, `LUME_TEST`), which prints
the source location, expression, and values on failure and keeps running after
a failed check. Older binaries still use hand-written boolean helpers and are
being migrated incrementally.

Coverage groups:

- **Smoke and engine:** core value smoke checks, engine state transitions,
  engine events, frame pacing and scene generation, frame high-water and
  in-flight reuse, render-thread and embedder teardown, and headless
  `Application`/config validation (invalid config and null root return 1).
- **Foundation:** SPSC ring FIFO and stress, semaphore, scheduler, task,
  coroutine, animation and animation lifetime.
- **Layout and text:** Taitank flex behavior, layout tree, coordinate units,
  text metrics, per-path font metrics cache, embedder typeface cache, text blob
  cache.
- **Widgets and input:** registry, widget tree, state layer, options/build
  factories, dirty propagation, callbacks, button click, gesture, text field
  and UTF-8 editing, input routing.
- **Benchmarks:** `test_bench_frame`, `test_bench_layout`, `test_bench_coroutine`,
  `test_bench_widget`, `test_bench_text`; these enforce the section 17 budgets
  in the release profile.

There is no offscreen render test yet; the visual-smoke row in section 19
remains planned. Tests are mcpp test binaries under `tests/`, and the benchmark
binaries print machine-readable lines and fail with a nonzero exit when a
release-profile measurement exceeds the gated budget.

## 19. Planned design (not implemented)

The following ideas are retained for future work. They are not part of the
v0.1.8 contract and the current code does not contain them.

- **RenderObject and BuildContext.** Widgets are the retained elements
  (configuration + identity + retained children), and child reconciliation is
  implemented in the widget layer. There is still no separate `RenderObject`
  tree or a `BuildContext` that can outlive its element; paint and layout stay
  on widgets. A future split could separate configuration from retained
  elements without changing the keyed-build API.
- **A separate layout tree.** Current widgets own their `LayoutNode` directly
  and there is no separate `LayoutTree` owner.
- **Keyed reconciliation and multi-child Build.** Implemented: `Key`,
  `Widget::ReconcileChildren`, `UpdateFrom`, and
  `BuildWidgets()`/`BuildChildren()`. Widgets are the retained elements; a
  separate `Element` type with the same lifecycle is deferred (see above).
- **Multiple in-flight frames and frame slots.** The earlier plan used three
  preallocated frame slots to pipeline presentation. The current design keeps
  one in-flight `Frame` and treats a missed presentation as fatal. Pipelining
  would need per-slot command buffers/text arenas and a non-fatal miss policy;
  it is deferred.
- **Render command expansion.** Transforms, opacity state, images, paths,
  lines, and resource handles (`FontId`, `ImageId`, `PathId`) are not present.
  The current command enum has the six commands listed in section 10.
- **Gesture arena and full multi-touch.** `PointerEvent::pointer_id`,
  per-pointer capture/click targets, pointer-aware cancel, and
  `GestureDetector` single-pointer tracking allow two detectors to drag
  simultaneously. One detector tracks one pointer; there is no gesture arena or
  pinch/rotation recognizer, and platform adapters emit pointer id 0 only (touch
  and pen contact ids are not wired).
- **Screen-reader and native IME bridges.** Accessibility semantics foundations
  exist (`SemanticRole`/`SemanticAction`/`SemanticFlag`, widget labels/roles, and
  `WidgetTree::Semantics()` snapshot); OS bridges (UIA/AT-SPI/NSAccessibility),
  action dispatch, and native tree sync are not wired. TextField IME preedit and
  Win32 `WM_IME_COMPOSITION` wiring exist; X11 XIM preedit, macOS marked text,
  candidate-window placement, and multi-line paint are not implemented.
- **Signal waiters, `WhenAll`/`WhenAny`, and gesture awaiters.** Suggested in
  [coroutines.md](coroutines.md) but not implemented; the runtime provides
  `NextFrame`, `Sleep`, and `AnimationController::Wait`.
- **Offscreen visual smoke tests.** No 64x64 offscreen render test exists yet.
- **macOS CI and a verified macOS adapter.** The adapter shell exists but is
  not built in CI and has not been exercised on a real macOS host (section 16,
  [backends.md](backends.md)).
- **Text shaping and DPI layers.** HarfBuzz shaping, a font fallback chain,
  multi-line paint and IME composition are outside the v0.1 line; the
  Windows logical-DIP layer is implemented (section 11).

## 20. Roadmap

Completed through v0.1.8:

1. Foundation: core types, SPSC ring, semaphore, Task and scheduler, state
   machine.
2. Engine: two-thread frame pipeline, command/event channels, application loop,
   single in-flight frame with fail-closed timeout.
3. Embedder: WGL and EGL window adapters, surface, replay, present, input, and
   ordered native teardown.
4. Layout and text: Taitank wrapper, box widgets, FreeType metrics, per-path
   font caches.
5. Widgets: `WidgetTree`, state layer, fluent options, hit testing, focus, and
   text editing.
6. Animation, gestures, stress tests, benchmarks, lint gates, packaging, and
   CI/CD.
7. Packaging: dual Linux and Windows MinGW OpenGL payloads in the release
   archive, built by separate Linux preflight and Windows payload CD jobs.

Completed through v0.2.0:

8. Keyed retained reconciliation and multi-child Build, per-tree ownership and
   thread checks, incremental bounds refresh, Windows logical-DIP scaling.
9. Input/accessibility foundations: hover, selection, IME preedit (Win32 wired),
   per-pointer capture/cancel, TextField horizontal scrolling, semantics
   snapshot.
10. Toolchain: mcpp 2026.12.18.1 with `mcpplibs.os` in build.mcpp, rolling native
    payload assets, differential PR tidy.

Remaining work is tracked as the planned items in section 19 and the open
decisions in section 21.

## 21. Open decisions

These are intentionally unresolved and will be settled with measurements:

1. **Thirdparty hoisting.** The resolver supports both layouts, but the
   bootstrap script that mutates a parent repository's submodules needs a
   decision: is modifying the parent `.gitmodules` acceptable, or should the
   consumer add the shared thirdparty submodules itself?
2. **Platform order.** Windows/MinGW/WGL and Linux/X11/EGL are the supported
   desktop adapters and are CI-covered. macOS needs a Tgfx revision that builds
   under Apple Clang `-Werror` and a verified adapter; Vulkan, D3D12, and Metal
   remain local or opt-in paths rather than CI-covered defaults.
3. **Text scope.** Single-line Latin-only shaping is enough for the first widget
   set. Full Unicode needs HarfBuzz and a fallback chain; the API is designed
   for it but the implementation is deferred.
4. **Task error model.** `Task<T>` currently cannot carry an error. Callers can
   return a status value or error type from a task. A future `Task<T, E>` is
   possible but not planned until a real use case appears.
5. **DPI scaling.** Windows now uses logical DIPs with embedder-owned DPI scale,
   physical pointer conversion, canvas paint scaling, logical viewport resize
   events, and per-monitor `WM_DPICHANGED` handling (section 11). macOS Retina
   logical-point scaling and Linux/X11 scale detection remain follow-ups.
6. **Declarative multi-child build.** Whether Lume adds keyed reconciliation
   (section 19) or keeps the thin single-child state layer is an open API
   question; the current state layer is deliberately small.
7. **Frame pipelining.** The single in-flight frame with a fatal presentation
   timeout is the current safety choice. Revisit only if a real workload needs
   more than one frame in flight and the timeout policy is redesigned.


