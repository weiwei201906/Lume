# Lume Architecture

Status: design baseline for v0.1. This document is normative for the layout,
threading, ownership, and data-flow rules. Code that violates an invariant here
is a bug even if it compiles.

## 1. Goals and constraints

Lume is a modern C++23 UI framework built as one mcpp package. It targets
desktop and mobile, uses Tgfx as the only GPU abstraction, Taitank for flexbox
layout, and C++ coroutines for animation and high-level interaction.

Hard constraints:

- C++23 modules, one mcpp package, no header-only public API.
- Google C++ style, clang-tidy clean, `const`-correct, no raw `new`/`delete`.
- ASCII only in source, scripts, and commit messages.
- Two application-visible threads at most: the UI thread and the render thread.
- The render thread is the only thread that touches Tgfx.
- The UI thread is the only thread that touches the element tree, Taitank, or
  animation state.
- Framework and render communicate only through bounded SPSC queues plus a
  semaphore protocol. No mutex-protected shared state on the frame path.
- No unbounded allocation or unbounded queue growth on the frame path.
- Key performance paths have stress tests with explicit budgets.

Non-goals for v0.1: multiple windows per process, multi-view rendering, a
declarative hot-reload runtime, accessibility trees, IME composition, and a
full Unicode text stack. The architecture leaves room for all of them.

## 2. Design principles

1. **One writer per mutable domain.** Every mutable object has exactly one
   owning thread. Cross-thread data is copied, moved, or referenced by an
   immutable handle.
2. **Bounded hand-off.** Every queue is fixed capacity. Backpressure is handled
   by dropping frames, never by growing memory or blocking input.
3. **Phase-ordered frames.** Input, coroutine resumption, build, layout, paint,
   submit, and present happen in a fixed order. No phase may run a later phase's
   work implicitly.
4. **Allocation is a measured event.** Steady-state frames must not allocate in
   the framework or render hot paths. Tests track allocation counts.
5. **Weak references are for cycles, not for ownership.** Ownership is always
   explicit and strong. Weak pointers appear only where a back-edge or a
   cross-layer handle would otherwise create a cycle or a lifetime dependency.
6. **Coroutines express sequences, tickers express per-frame math.** A
   coroutine is a control-flow tool, not a replacement for a ticker loop.
7. **The public API is small.** Internals are importable for tests, but the
   root module re-exports only the stable surface.

## 3. Layer map

```
+---------------------------------------------------------------+
| Application code                                              |
|   widgets, state objects, routes, user coroutines              |
+---------------------------------------------------------------+
| Framework layer                                               |
|   Widget -> Element -> RenderObject                           |
|   build, Taitank layout, paint recording, gestures, animation  |
+---------------------------------------------------------------+
| Engine layer                                                  |
|   EngineState, FrameScheduler, CoroutineScheduler              |
|   SPSC command/event rings, frame slots, resource handles      |
+---------------------------------------------------------------+
| Embedder layer                                                |
|   Tgfx Window/Device/Surface, input pump, present, DPI, fonts  |
+---------------------------------------------------------------+
| OS / GPU                                                      |
+---------------------------------------------------------------+
```

The framework and embedder never include each other's private headers. The
engine is the only layer that knows both sides. This is the Flutter split
(Framework / Engine / Embedder) with C++ modules as the boundary.

"Flat" means the application-facing render API is not a deep inheritance
hierarchy. A widget describes itself; a render object records commands; the
embedder replays commands. There is no renderer class hierarchy exposed to
users.

## 4. Module map

```
lume                     public root, re-exports the stable surface
lume.core                geometry, color, handles, Result, logging
lume.config              gflags-backed immutable configuration
lume.foundation          SPSC ring, semaphore, Task, scheduler
lume.render              command stream, display list, resources
lume.layout              Taitank wrapper, constraints, layout tree
lume.text                FreeType CPU text metrics (layout thread)
lume.widget              Widget base and WidgetRegistry
lume.widget.row          Row flex container (Taitank)
lume.widget.column       Column flex container (Taitank)
lume.widget.text         Text widget
lume.widget.button       Button widget
lume.widget.text_field   single-line focusable text input
lume.widget.defaults     re-exports the concrete widgets and registration
lume.animation           Ticker, AnimationController, curves
lume.gesture             events, hit testing, recognizers, arena
lume.engine              state machine, frame scheduler, engine loop
lume.embedder            Tgfx window/surface, platform input
lume.app                 Application, run(), lifecycle
```

Dependency direction is strictly downward:

```
lume.app -> lume.engine -> lume.embedder
                    |             |
                    v             v
              lume.framework  lume.render
                    |
                    v
              lume.foundation -> lume.core
```

`lume.render` must not import `lume.widget`. `lume.embedder` must not import
`lume.widget`. `lume.core` imports nothing from Lume.

## 5. Threading model

Exactly two long-lived threads:

| Thread | Owns | May touch |
|---|---|---|
| UI thread | element tree, Taitank tree, tickers, coroutine scheduler, display-list encoder | framework, engine API, command producer side |
| Render thread | Tgfx device/context/surface, resource tables, command consumer side, platform event pump | embedder, engine state machine, event producer side |

Rules:

- `Application::Run` blocks the calling thread and turns it into the UI thread.
- The render thread is created by `Engine::Start` and joined by `Engine::Stop`.
- The UI thread never calls a Tgfx function. The render thread never calls a
  framework function.
- The render thread owns the native window message pump. Input events are
  copied into the event ring and consumed by the UI thread at the next frame
  boundary. There is no GLFW dependency: the embedder creates the platform
  window itself and hands its native handle to Tgfx (WGL on Windows, EGL on
  X11/Android, Metal on Apple).
- Pointer messages become `PointerEvent` values. The UI thread hit-tests the
  widget tree at the event position and bubbles the event from the hit widget
  to its weak parent links until a widget handles it. Click dispatch is the
  first consumer of this path; gestures will reuse it.
- Resize messages become `EngineEvent::kResize` values. The UI thread updates
  the viewport and reruns Taitank layout before painting the next frame.
- Configuration is parsed once by gflags into an immutable `Config` snapshot.
  No layer reads argv or global flags after startup.
- The UI thread submits one frame and then blocks on the frame-presented
  semaphore. This is the frame synchronization point; it keeps at most one
  frame in flight and makes backpressure explicit.
- A `std::atomic<EngineState>` is the only state read by both threads without a
  queue. It is advisory; events are authoritative.
- No `std::mutex` on the steady-state frame path. Mutexes are allowed during
  startup, shutdown, font loading, and tests.

The process has no third framework thread. A future worker pool is allowed only
for tasks that return immutable results through the event ring.

## 6. Ownership and weak_ptr policy

### 6.1 Element tree

```
ElementTree
  owns std::shared_ptr<Element> root_

Element
  std::weak_ptr<Element> parent_          // back-edge, breaks the cycle
  std::vector<std::shared_ptr<Element>> children_  // strong ownership
  std::weak_ptr<layout::LayoutNode> layout_        // layout tree owns it
```

- Children are strong: a parent owns its children for as long as the parent is
  alive. This matches the visual tree and makes teardown deterministic.
- Parent links are weak: a child must not keep its parent alive. This is the
  only way a removed subtree can be destroyed promptly.
- `Parent()` returns `std::shared_ptr<Element>` for structural operations. Hot
  downward traversals use `Element&` and never lock a parent pointer.
- `BuildContext` holds `std::weak_ptr<Element>` to the element being built. A
  context cannot outlive its element; locking fails loudly in debug builds.

### 6.2 Layout tree

`LayoutTree` strongly owns one `LayoutNode` per element, in a slot map with
stable addresses. `LayoutNode` wraps a Taitank node. `Element` holds
`std::weak_ptr<LayoutNode>`.

Why weak here: the layout tree and the element tree have different rebuild
lifetimes. An element can outlive a layout node during a deferred detach. The
weak pointer lets the element observe "my layout node is gone" instead of
dangling. The layout tree is the single strong owner, so there is exactly one
lifetime authority.

The element caches `LayoutNode* layout_raw_` for the duration of one layout
pass. The cache is invalidated whenever the weak pointer is replaced or the
node is detached. Painter and layout code use the raw pointer; only structural
code locks the weak pointer.

### 6.3 Why not weak children

Weak children would make traversal and painting unpredictable: a child could
disappear between hit testing and painting. Strong children plus a weak parent
gives deterministic ownership and no cycles. This is the Flutter model.

### 6.4 Render resources

The UI thread never owns a Tgfx object. It owns generational handles
(`FontId`, `ImageId`, `PathId`). The render thread owns the resource table and
resolves handles. A handle is 64 bits: 32-bit index plus 32-bit generation. A
stale handle is rejected, not dereferenced.

## 7. Frame pipeline

One frame has seven ordered phases on the UI thread, then three on the render
thread.

UI thread:

1. **Drain** - pop engine events until empty. Apply resize, surface, and input
   events. Coalesce pointer moves so at most one move per pointer is applied
   per frame.
2. **Resume** - run the coroutine scheduler with a budget. This is where
   animation tickers and high-level interaction coroutines advance. Coroutines
   may mark elements dirty but may not build or paint.
3. **Build** - rebuild dirty elements top-down. Reconcile child lists. Update
   Taitank node styles and child order.
4. **Layout** - run Taitank from the root with the viewport constraints.
   Measure functions read cached font metrics. Layout writes absolute rects.
5. **Paint** - traverse the render objects in paint order and append commands to
   the current frame slot's display list. No allocation after warm-up.
6. **Submit** - publish the frame to the SPSC command ring and release the
   render-thread semaphore.
7. **Wait** - block on the frame-presented semaphore. The render thread releases
   it after the frame is presented, so at most one frame is in flight.

Render thread:

1. **Acquire** - pump the native message loop, then pop one frame from the
   command ring; if empty, wait on the command semaphore with a short timeout
   so window messages stay responsive.
2. **Replay** - schedule a `RenderFrameTask` coroutine on the render-thread
   scheduler. The task clears the canvas, replays commands into Tgfx, and
   presents.
3. **Publish** - release the frame-presented semaphore and push
   `FramePresented` to the event ring.

If the render thread has not returned a slot by the time the UI thread wants to
build, the UI thread skips the frame (`FrameResult::kDeferred`) and keeps its
dirty bits. It never blocks input and never allocates a new slot.

### Frame storage

The UI thread owns one `Frame` whose command vector capacity is reserved from
`--command_budget`. Because exactly one frame is in flight, the UI clears and
reuses the same command buffer only after `FramePresented`; the steady-state
frame path does not allocate command storage.
Text commands carry a `std::string_view` into widget-owned text, which stays
alive until the render thread finishes the frame. The command ring transports a
`shared_ptr<Frame>` for ownership clarity.

The target design replaces the single shared frame with three preallocated frame
slots (commands plus a text/path payload arena) so future pipelining can have
more than one frame in flight without allocating.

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

Every accepted transition emits an event to the UI thread. Rejected commands
emit `Error` with the command kind and current state; they never assert in
release builds.

### Semaphore protocol

There are two frame semaphores:

- `frame_submitted`: released by the UI thread after pushing a frame; acquired
  by the render thread when the command ring is empty.
- `frame_presented`: released by the render thread after presenting a frame;
  acquired (with timeout) by the UI thread before it builds the next frame.

The render loop is:

```
while state != Stopped:
    pump native messages
    if not command_queue.try_pop(frame):
        frame_submitted.try_acquire_for(8ms)
        continue
    render(frame)
    frame_presented.release()
```

The UI loop is:

```
while state != Stopped:
    build frame
    command_queue.push(frame)
    frame_submitted.release()
    frame_presented.try_acquire_for(250ms)
```

A semaphore release is a hint, not a counted event. The consumer drains its
queue after every wake, so extra releases cause at most one extra loop
iteration. The semaphores never carry data and never order payloads; the SPSC
queues do that.

### Shutdown

1. UI stops submitting and sends `Stop`.
2. Render thread enters `Stopping`, discards queued frames, releases every
   frame slot it owns, presents nothing, and emits `Stopped`.
3. UI drains remaining events, joins the render thread, and destroys queues.
4. Slots are destroyed only after the join. A slot is never touched by both
   threads at once.

## 9. SPSC queues and backpressure

`SpscRingQueue<T, Capacity>` is a compile-time-capacity, lock-free single
producer/single consumer ring.

- Capacity is a power of two; index wrapping is a mask.
- Head and tail are monotonically increasing counters, so a full queue uses all
  slots.
- Producer and consumer cache the opposite index in their own cache line.
  This removes most cross-core loads from the push/pop fast path.
- `try_push` and `try_pop` are the only operations on the frame path. They never
  allocate, never block, and never throw.
- Each direction has its own queue; there is no bidirectional queue.

Queues:

| Queue | Direction | Element | Capacity | Overflow policy |
|---|---|---|---|---|
| command ring | UI -> render | `EngineCommand` (16 B) | 64 | reject frame, keep dirty |
| event ring | render -> UI | `EngineEvent` (48 B) | 256 | coalesce moves, drop redundant moves |
| frame slots | shared ownership | `FrameSlot` | 3 | skip frame |

Command ring full is a programming error or a stalled render thread. The UI
records a dropped-frame metric and retries next tick. Event ring full drops
pointer-move events first; down/up/resize/quit events are never dropped. If the
ring is full of non-droppable events, the render thread sets a fault flag and
the engine transitions to `Failed`.

## 10. Render command stream

Commands are POD, trivially copyable, and fixed size. Variable-length data lives
in the slot's payload arena and is referenced by `(offset, length)`.

Command set for v0.1:

- `Clear`, `Save`, `Restore`
- `Translate`, `Scale`, `Rotate`, `SetMatrix`
- `ClipRect`, `ClipRRect`
- `DrawRect`, `DrawRRect`, `DrawCircle`, `DrawLine`
- `DrawPath`
- `DrawImageRect`
- `DrawTextRun`
- `SetOpacity`

Rules:

- The encoder owns clip/transform state on the UI thread. The render thread
  replays the same state; it does not recompute layout.
- Paint state is fully specified per command. There is no implicit "current
  paint" that a missing command could corrupt.
- Unsupported commands are skipped with a counter, not an assert, so a newer UI
  can run on an older renderer during bring-up.
- The renderer never calls back into the framework during replay.

## 11. Layout

Taitank is wrapped by `lume.layout`; Taitank headers never appear in public
Lume headers.

- `LayoutTree` owns the Taitank root and one `LayoutNode` per element.
- Styles are diffed: an element marks its node dirty only if a layout-affecting
  property changed. Text changes mark the measure function dirty.
- Layout runs on the UI thread. Taitank is not thread-safe and is never touched
  by the render thread.
- The measure callback uses a `FontMetricsCache` owned by the UI thread. The
  cache is populated at startup from the embedder's font table and updated by
  `FontLoaded` events. A missing font falls back to a deterministic default
  metric so layout stays finite.
- Layout results are written into `LayoutResult` (rect, baseline, overflow) and
  are read by paint and hit testing. No allocation per node in steady state.

### Coordinate units and DPI

Widget, layout, pointer, and font-size units are **physical device pixels**.
There is no logical/DIP unit and no implicit scale factor in v0.1:

- `Application` sets the root layout size from `Config::window_width/height` and
  from `kResize` event dimensions verbatim. `Widget::Layout`, Taitank,
  `Bounds()`, paint commands, and hit testing all use those numbers as device
  pixels.
- Pointer events reach `HitTest` in device-pixel coordinates. The Win32 adapter
  forwards `WM_*` client coordinates, X11 forwards X event coordinates, and the
  macOS adapter multiplies Cocoa points by the backing scale factor so all
  three agree with the surface size.
- `FontMetrics::Measure` interprets `font_size` as a pixel size
  (`FT_Set_Pixel_Sizes`) and the embedder constructs `tgfx::Font` with the same
  number, so text is measured and drawn in device pixels.
- The Windows adapter opts into per-monitor DPI awareness v2, so the OS does
  not bitmap-stretch the window. That is not DPI scaling: Lume has no
  `WM_DPICHANGED` handling and does not re-layout when a window moves to a
  display with a different scale factor. The macOS adapter reports backing
  pixels for the same reason.
- The contract is checked by `tests/test_coordinate_units.cpp`: a 1280x720
  device-pixel viewport produces exactly 1280x720 layout bounds and pointer
  coordinates hit-test in that same space.

Consequence and limitation: on a 150% or 200% display the UI is physically
smaller than a DIP-based toolkit would render, and applications that want DPI
scaling must apply their own scale factor to widget dimensions and font sizes.
A future embedder-level logical-DIP layer can add scaling without changing the
widget API, but it is not implemented and is tracked in section 20.

## 12. Coroutines

The full model is in [coroutines.md](coroutines.md). The invariants:

- Coroutines run on the UI thread only.
- `Task<T>` is lazy, move-only, and non-throwing.
- The scheduler is intrusive and allocation-free after warm-up.
- `co_await NextFrame()` is the only way a coroutine observes a frame.
- Animations use one ticker per controller, not one coroutine per frame.
- Gesture recognizers are state machines; coroutines are used only for
  high-level gesture sequences.
- No coroutine may block, take a lock, or touch Tgfx.

## 13. Text and fonts

v0.1 supports a single default typeface and UTF-8 text runs with simple
left-to-right shaping. The interfaces are shaped so HarfBuzz and a full font
fallback chain can be added without changing the widget API.

- The UI thread measures with cached metrics; it never shapes.
- The render thread owns `tgfx::Typeface` and `tgfx::Font` objects.
- A text run carries a font handle, UTF-8 bytes in the payload arena, and a
  style. The render thread shapes and caches glyph runs by hash.
- Font loading is an engine event. Until it arrives, the default metrics are
  used; a later event marks all text dirty once.

## 14. Error handling

- Public fallible operations return `Result<T>` (a `std::expected` alias);
  errors are values, not exceptions.
- Exceptions are disabled in framework code. `operator new` failure terminates;
  there is no recoverable out-of-memory path in v0.1.
- A failed engine transition moves to `Failed`, emits one `Error` event, and
  stops accepting frames. It does not call `std::abort` in release builds.
- Debug builds use `LUME_DCHECK` for invariants. Release builds use counters and
  fail closed (skip the command, drop the frame) rather than corrupt state.
- Resource handles are validated by generation; stale handles are ignored and
  counted.

## 15. Public API sketch

```cpp
namespace lume {

struct Config {
  std::string window_title{"Lume"};
  int window_width{1280};
  int window_height{720};
  int target_fps{60};
  int max_frames{0};
  std::size_t command_capacity{64};
  std::size_t event_capacity{256};
  std::string font_path;
};

auto CreateConfig(int* argc, char*** argv) -> std::shared_ptr<Config>;

class Application {
 public:
  explicit Application(std::shared_ptr<const Config> config = nullptr);
  ~Application();

  Application(const Application&) = delete;
  Application& operator=(const Application&) = delete;

  // Blocks the calling thread. The calling thread becomes the UI thread.
  auto Run(std::shared_ptr<Widget> root) -> int;
  void Stop();
};

}  // namespace lume
```

Window identity and size are set by application code on the mutable `Config`
returned by `CreateConfig`. gflags only carries runtime knobs (`target_fps`,
`max_frames`, queue capacities, font path). Widgets are mutable nodes with a
strong child / weak parent tree; a stateless immutable-widget layer can be added
above it without changing the engine.

## 16. Build, packaging, and thirdparty

- The package is built by mcpp: `mcpp build`, `mcpp test`.
- Tgfx and its native dependencies are built once by
  `scripts/build-thirdparty.sh` into `thirdparty/_install/<triple>`.
- `build.mcpp` locates the thirdparty root with this order:
  1. `LUME_THIRDPARTY_DIR` (absolute path),
  2. the parent directory of the package when the package is nested at
     `<project>/thirdparty/Lume` (the user-facing layout),
  3. `<package>/thirdparty` (standalone Lume development).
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

- All scripts are bash. No PowerShell scripts are committed.
- The checked-in scripts are limited to bootstrap, thirdparty build, build,
  test, tidy, format, ascii check, and benchmark. One-off experiments are not
  committed.

## 17. Performance budgets

Measured on a 4-core desktop, release build, 1280x720, 60 Hz:

| Path | Budget |
|---|---|
| SPSC push+pop, same core | <= 12 ns per pair |
| SPSC push+pop, cross core | <= 60 ns per pair |
| Frame encode (10k commands) | <= 0.6 ms |
| Taitank layout (5k nodes) | <= 1.2 ms |
| Coroutine resume | <= 25 ns per resume |
| Steady-state frame allocations | 0 |
| Command ring overflow | 0 in stress tests |
| UI thread wake-to-frame | <= 1.0 ms p99 |

The budget constants live in `tests/bench_budget.h`; the table above is the
promise and the header restates each row. The frame encode, Taitank layout, and
coroutine resume rows are enforced by `tests/test_bench_frame.cpp`,
`tests/test_bench_layout.cpp`, and `tests/test_bench_coroutine.cpp`. Each
benchmark prints a stable `name=value` line with the measured value, the
documented budget, the gated budget, the CI margin (5x, the top of the allowed
2-5x window), and a pass/fail status.

The table is a release-build claim, so `scripts/bench.sh` runs the benchmark
binaries with the mcpp release profile and fails when a measurement exceeds the
gated budget. A plain `mcpp test` builds the unoptimized dev profile: it still
runs and reports the benchmarks, but prints `status=unoptimized` instead of
failing, because -O0 timings are not comparable with release numbers. CI runs
both: `scripts/test.sh` for correctness and `scripts/bench.sh` for the gate.

`tests/bench_alloc.h` replaces the global allocation functions and asserts zero
steady-state allocations on the frame encode/replay path and on the coroutine
warm path, matching the "steady-state frame allocations | 0" row. Allocation
counts are comparable in both profiles, so that check always applies. The SPSC
and wake-to-frame rows stay design targets measured on demand because they need
real hardware drivers; stress tests remain correctness checks and do not assert
timing.

## 18. Testing

- **Smoke:** create an application in headless mode, run one frame, stop.
- **Correctness:** ring FIFO under two threads, state-machine transition table,
  task scheduler ordering and cancellation, element ownership and detach.
- **Stress:** 10M SPSC items, 1M coroutine resumes, 100k element build/layout
  cycles, 10k frames of encode/replay without allocation growth.
- **Leak checks:** element tree teardown with weak_ptr observers, layout node
  detach, frame slot return on every path.
- **Visual smoke:** offscreen 64x64 Tgfx surface; draw a known pattern; compare
  a small checksum, not a golden image, to stay backend-neutral.

Tests are mcpp test binaries under `tests/`. Benchmarks live beside them, print
a machine-readable line, and fail with a non-zero exit when the release-profile
measurement exceeds the gated budget.

## 19. Roadmap

1. Foundation: core types, SPSC ring, semaphore, Task and scheduler, state
   machine. (current)
2. Headless engine: frame slots, command ring, event ring, application loop,
   smoke test.
3. Tgfx embedder: WGL window, surface, replay, present, input.
4. Layout: Taitank wrapper, box widgets, text measure.
5. Widgets: Element tree, build/layout/paint, hit testing.
6. Coroutine animation and gesture sequences.
7. Stress suites, clang-tidy gate, packaging and consumer fixture.

## 20. Open decisions

These are intentionally unresolved and will be settled with measurements:

1. **Thirdparty hoisting.** The resolver supports both layouts, but the
   bootstrap script that mutates a parent repository's submodules needs a
   decision: is modifying the parent `.gitmodules` acceptable, or should the
   consumer add the shared thirdparty submodules itself?
2. **Platform order.** Windows/MinGW/WGL and Linux/X11/EGL are the supported
   desktop adapters. macOS needs an Objective-C++ shell around CGL or a
   CAMetalLayer before the Metal backend can be wired; Metal and D3D12 are
   later targets.
3. **Text scope.** Latin-only shaping is enough for the first widget set. Full
   Unicode needs HarfBuzz and a fallback chain; the API is designed for it but
   the implementation is deferred.
4. **Task error model.** `Task<T>` currently cannot carry an error. Callers can
   return `Result<T>` from a task. A future `Task<T, E>` is possible but not
   planned until a real use case appears.
5. **DPI scaling.** v0.1 coordinates are physical device pixels (section 11).
   Whether to introduce a logical-DIP layer at the embedder boundary, and how
   to react to a DPI change at runtime, is deferred until the platform adapters
   expose a scale factor.

