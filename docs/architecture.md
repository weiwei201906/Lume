# Lume Architecture
This page is the **normative contract** for Lume's layers, threading, ownership, frame flow, and limits at
**v0.2.1**; code that breaks an invariant here is a bug even if it compiles. Start with the layer and thread maps
(sections 3 and 5), then the frame pipeline (section 7); [widgets.md](widgets.md) covers API and behavior,
[coroutines.md](coroutines.md) the coroutine model, [backends.md](backends.md) platform support, and
[packaging.md](packaging.md) artifacts. Deferred work (section 19) is not part of the contract.

## Architecture diagrams

The **dynamic overview** below is served by GitDiagram from the current repository;
use **Regenerate** on GitDiagram after structural changes. The detailed **Mermaid
flowchart** is refreshed from GitDiagram's Markdown twin by
`.github/workflows/gitdiagram.yml` (daily at 04:23 UTC and on manual dispatch).

[![Architecture diagram of weiwei201906/Lume](https://gitdiagram.com/weiwei201906/lume/diagram.png)](https://gitdiagram.com/weiwei201906/lume?utm_source=readme&utm_medium=picture)

<!-- GITDIAGRAM:MERMA:START -->
```mermaid
flowchart TD

subgraph group_framework["UI framework"]
  node_config["Configuration<br/>[config.cpp]"]
  node_app["Application<br/>[app.cpp]"]
  node_widget_tree["Widget tree<br/>[widget.cpp]"]
  node_widgets["Widgets and state"]
  node_layout["Flex layout<br/>[layout.cpp]"]
  node_gestures["Gestures and input<br/>[gesture.cpp]"]
  node_paint["Paint recording<br/>[render.cppm]"]
end

subgraph group_runtime["Engine runtime"]
  node_engine["Engine state<br/>[state.cppm]"]
  node_render_thread["Render thread<br/>[render_thread.cpp]"]
  node_foundation["Queues and scheduler"]
end

subgraph group_text_motion["Text and animation"]
  node_animation["Animation<br/>[animation.cpp]"]
  node_font_metrics["Font metrics<br/>[font_metrics.cpp]"]
  node_font_size["Font size rules<br/>[font_size.h]"]
end

subgraph group_embedder["Native embedder"]
  node_native_window["Native window"]
  node_typeface_cache["Typeface cache<br/>[typeface_cache.h]"]
  node_blob_cache["Text blob cache<br/>[text_blob_cache.h]"]
  node_teardown["Window teardown"]
  node_platform_api["Platform interface<br/>[platform.h]"]
  node_platform_events["Raw input events<br/>[platform_events.h]"]
  node_linux_adapter["Linux adapter<br/>[linux.cpp]"]
  node_windows_adapter["Windows adapter<br/>[win32.cpp]"]
  node_mac_adapter["macOS adapter<br/>[macos.mm]"]
end

node_developer(("App developer"))
node_tgfx["Tgfx graphics"]

node_developer -->|"configures"| node_config
node_developer -->|"runs"| node_app
node_app -->|"uses"| node_config
node_app -->|"owns root"| node_widget_tree
node_widget_tree -->|"mounts"| node_widgets
node_widgets -->|"uses"| node_layout
node_widgets -->|"records paint"| node_paint
node_widget_tree -->|"routes input"| node_gestures
node_app -->|"starts"| node_engine
node_engine -->|"uses channels"| node_foundation
node_engine -->|"dispatches work"| node_render_thread
node_render_thread -->|"consumes commands"| node_paint
node_widgets -->|"measures text"| node_font_metrics
node_font_metrics -->|"validates sizes"| node_font_size
node_native_window -->|"validates sizes"| node_font_size
node_native_window -->|"resolves fonts"| node_typeface_cache
node_native_window -->|"caches text"| node_blob_cache
node_native_window -->|"creates and polls"| node_platform_api
node_native_window -->|"orders cleanup"| node_teardown
node_platform_api -->|"uses event types"| node_platform_events
node_linux_adapter -->|"implements"| node_platform_api
node_windows_adapter -->|"implements"| node_platform_api
node_mac_adapter -.->|"implements"| node_platform_api
node_native_window -->|"draws and presents"| node_tgfx
node_platform_api -->|"creates graphics window"| node_tgfx
node_widgets -->|"uses animations"| node_animation
node_animation -->|"schedules coroutines"| node_foundation

click node_config "https://github.com/weiwei201906/lume/blob/main/src/config/config.cpp"
click node_app "https://github.com/weiwei201906/lume/blob/main/src/app/app.cpp"
click node_widget_tree "https://github.com/weiwei201906/lume/blob/main/src/widget/widget.cpp"
click node_widgets "https://github.com/weiwei201906/lume/tree/main/src/widget"
click node_layout "https://github.com/weiwei201906/lume/blob/main/src/layout/layout.cpp"
click node_gestures "https://github.com/weiwei201906/lume/blob/main/src/gesture/gesture.cpp"
click node_paint "https://github.com/weiwei201906/lume/blob/main/src/render/render.cppm"
click node_engine "https://github.com/weiwei201906/lume/blob/main/src/engine/state.cppm"
click node_render_thread "https://github.com/weiwei201906/lume/blob/main/src/engine/render_thread.cpp"
click node_foundation "https://github.com/weiwei201906/lume/tree/main/src/foundation"
click node_animation "https://github.com/weiwei201906/lume/blob/main/src/animation/animation.cpp"
click node_font_metrics "https://github.com/weiwei201906/lume/blob/main/src/text/font_metrics.cpp"
click node_font_size "https://github.com/weiwei201906/lume/blob/main/src/text/font_size.h"
click node_native_window "https://github.com/weiwei201906/lume/blob/main/src/embedder/embedder_common.cpp"
click node_typeface_cache "https://github.com/weiwei201906/lume/blob/main/src/embedder/typeface_cache.h"
click node_blob_cache "https://github.com/weiwei201906/lume/blob/main/src/embedder/text_blob_cache.h"
click node_teardown "https://github.com/weiwei201906/lume/blob/main/src/embedder/native_window_teardown.h"
click node_platform_api "https://github.com/weiwei201906/lume/blob/main/platform/platform.h"
click node_platform_events "https://github.com/weiwei201906/lume/blob/main/platform/platform_events.h"
click node_linux_adapter "https://github.com/weiwei201906/lume/blob/main/platform/linux.cpp"
click node_windows_adapter "https://github.com/weiwei201906/lume/blob/main/platform/win32.cpp"
click node_mac_adapter "https://github.com/weiwei201906/lume/blob/main/platform/macos.mm"

classDef toneNeutral fill:#f8fafc,stroke:#334155,stroke-width:1.5px,color:#0f172a
classDef toneBlue fill:#dbeafe,stroke:#2563eb,stroke-width:1.5px,color:#172554
classDef toneAmber fill:#fef3c7,stroke:#d97706,stroke-width:1.5px,color:#78350f
classDef toneMint fill:#dcfce7,stroke:#16a34a,stroke-width:1.5px,color:#14532d
classDef toneRose fill:#ffe4e6,stroke:#e11d48,stroke-width:1.5px,color:#881337
classDef toneIndigo fill:#e0e7ff,stroke:#4f46e5,stroke-width:1.5px,color:#312e81
classDef toneTeal fill:#ccfbf1,stroke:#0f766e,stroke-width:1.5px,color:#134e4a
class node_config,node_app,node_widget_tree,node_widgets,node_layout,node_gestures,node_paint toneBlue
class node_engine,node_render_thread,node_foundation toneAmber
class node_animation,node_font_metrics,node_font_size toneMint
class node_native_window,node_typeface_cache,node_blob_cache,node_teardown,node_platform_api,node_platform_events,node_linux_adapter,node_windows_adapter,node_mac_adapter toneRose
class node_developer,node_tgfx toneIndigo
```
<!-- GITDIAGRAM:MERMA:END -->

## 1. Goals and constraints
Lume is a C++23 UI framework built as one mcpp library on **Tgfx** (only GPU abstraction), **Taitank** (flexbox),
FreeType (CPU text metrics), and C++ coroutines (animation and high-level interaction).

- C++23 modules, one mcpp package, no header-only API; Google style, clang-tidy clean, no raw `new`/`delete`;
  ASCII-only sources, scripts, docs, and commits.
- **Two application-visible threads only** (UI and render). **Only the render thread touches Tgfx**; only the UI
  thread touches the widget tree, Taitank, or animation state. **Bounded SPSC channels** plus semaphores connect
  them; no mutex on the frame path.
- **At most one frame is in flight**; a missed presentation is fatal, and no queue or allocation grows unboundedly
  on the frame path.

## 2. Design principles
1. **One writer per mutable domain.** One owning thread per mutable object; cross-thread data is copied, moved, or
   immutable.
2. **Bounded hand-off.** Fixed-capacity queues; backpressure drops frames or fails closed.
3. **Phase-ordered frames.** Input, ticks, resumption, build, sampling, layout, paint, submit, and wait, in that
   order; build runs before scene sampling so `SetState` is visible immediately.
4. **Allocation is measured.** Steady state is the unchanged-tree path: idle layout plus paint into a reused
   `Frame`; dirty Taitank relayout is tracked, not promised zero.
5. **Fail closed.** Frame reuse, invalid config, budget overflow, control-event overflow, or a missed presentation
   is reported or rejected, never silently corrupting state.

## 3. Layer map
| **Layer** | **Owns** | **Lifetime and thread** |
| --- | --- | --- |
| Application code | widgets, `State` objects, routes, user coroutines | app-owned; driven on the UI thread |
| Framework (`lume.widget`, `lume.animation`, `lume.gesture`) | `Widget`/`WidgetTree`, build layer, Taitank nodes, focus/capture/hover, paint recording, semantics | UI thread; state lives with the root and its `WidgetTree` |
| Engine (`lume.engine`, `lume.foundation`) | state machine, `RenderThread`, `CoroutineScheduler`, channels, semaphores, in-flight `Frame` | UI produces frames/events; render consumes and owns the state machine |
| Embedder (`lume.embedder`, `platform/`) | native window, Tgfx objects, input pump, replay/present, DPI, text caches | render thread; macOS window/surface hooks run on the main thread; closed before the render thread exits |
| OS / GPU | native windowing, driver, presentation | outside Lume; reached only through the embedder and Tgfx |

The widget layer never imports the embedder or engine; `lume.engine.render` owns the window and replay loop, and
`lume.app` imports the embedder only to pump the main thread. The render API is **flat**: widgets record into a
`Frame` replayed by the embedder; no renderer hierarchy, `Element`, or `RenderObject`.

## 4. Modules and dependencies
Dependency direction is downward: `lume.core` imports nothing from Lume; `lume.render` and `lume.embedder` never
import `lume.widget`; `lume.widget` imports only `lume.core`, `lume.layout`, `lume.render`, and `lume.text`. The
root re-exports twelve modules: `lume.core`, `lume.config`, `lume.foundation`, `lume.render`, `lume.layout`,
`lume.text`, `lume.widget.defaults`, `lume.animation`, `lume.gesture`, `lume.engine`, `lume.embedder`, and
`lume.app`; `lume.widget.defaults` re-exports and registers the concrete widgets.

## 5. Threading model
- **UI thread** owns the widget tree, `WidgetTree`, Taitank nodes, animations, the coroutine scheduler, and `Frame`
  encoding.
- **Render thread** owns the native window, Tgfx device/context/surface, text caches, replay, and the event pump; on
  macOS window/surface creation runs on the main thread via `PlatformWindow::RunOnWindowThread`, while the render
  thread still submits and replays.

Rules:

- `Application::Run` blocks the caller and makes it the UI thread; it is **not re-entrant** (a second call returns
  1). `RenderThread::Start` creates the thread, `Stop` sets the stop flag and releases semaphores, `Wait` joins it;
  **`Wait` is unbounded** (section 7.2).
- **The UI thread never calls Tgfx; the render thread never calls a widget function.** No GLFW: the embedder creates
  the platform window and hands its native handle to Tgfx (WGL, EGL, CGL/Metal).
- Pointer/key messages become `EngineEvent` values routed by `WidgetTree` (section 6.3); resize/DPI changes become
  `EngineEventType::kResize` and trigger relayout (section 11).
- Configuration is parsed once by `mcpplibs.cmdline` into an immutable `Config`; no layer reads argv after startup.
  Directly constructed configs are validated with `ValidateConfig`.
- The UI thread submits one frame, then waits for replay completion, keeping **at most one frame in flight**.
- Shared state is limited to small atomics: published `EngineState` (advisory), `running`/`stop` flags,
  event-overflow state, and drop counters; events and frames carry the payloads. **No `std::mutex` on the
  steady-state frame path**; mutexes are allowed during startup, shutdown, font loading, and tests.

### Native teardown order
Tgfx objects retain handles into the native window, so `NativeWindow::Close` releases in order **canvas, surface,
text blobs, typefaces, context, device, Tgfx window, then platform window/display**
(`src/embedder/native_window_teardown.h`). The render thread closes the window on every exit through an explicit
close plus a `WindowCloser` guard; `Close` is idempotent. On macOS teardown marshals to the main thread while
`Application` and `RenderThread::Wait` pump the platform queue.

## 6. Ownership and lifetime {#6-ownership-and-lifetime}
### 6.1 Widget tree
- **Children are strong; parent links are weak** (`Parent()` locks the weak edge; `ParentRaw()` is lock-free
  traversal). **Each `Widget` owns one `LayoutNode`**; Taitank nodes hold raw parent/child links valid while the
  tree is alive, with no separate `LayoutTree` owner.
- `AddChild` ignores null/self, rejects ancestors, duplicate-key siblings (throw before mutation), and duplicate
  same-parent children; reparenting validates the layout insert first. `LayoutNode::InsertChild` rejects null, self,
  duplicate, out-of-range index (`[0, ChildCount()]`), measured parents (Text and other measured nodes are leaves),
  and ancestor cycles; a refused insert leaves both trees unchanged.
- **A child may outlive its parent**: the parent destructor removes each child from its layout node and clears its
  `parent_`, `parent_raw_`, and `tree_`. `AdoptChildren`/`AdoptTree` repair constructor-built weak links on mount or
  first layout; `Mount` is the authority for `Parent()` before that.
- **A widget belongs to at most one `WidgetTree`**; reparenting a mounted widget detaches it from the old tree and
  clears stale focus, capture, and hover in both trees.

### 6.2 WidgetTree, build layer, and State
`WidgetTree` owns the root `shared_ptr`, focus, click target, per-pointer capture, hovered widget, dirty-build
queue, paint `Generation()`, and owner thread; `Application` owns one for the root passed to `Run`. **Public tree
calls from another thread are rejected and counted in `ThreadViolations()` without mutating state.** `Generation()`
is per tree; `GlobalSceneGeneration()`/`MarkPaintDirty()` remain the thread-local compatibility epoch read by the
loop, and legacy static focus/click helpers see only calling-thread trees plus a thread-local detached slot.
`BuildableWidget` builds one child or a list (`BuildWidget`/`Build`, `BuildWidgets`/`BuildChildren`).

- **Build scheduling:** `MarkNeedsBuild`/`SetState` enqueue in the dirty deque with an O(1) per-widget marker;
  `Build()` runs one pass and defers `SetState` during a build to the next. **At most 1024 builds per pass**;
  remaining widgets stay queued.
- **Widgets are the retained elements.** `ReconcileChildren` matches a rebuilt child by `Widget::TypeId()` + `Key`
  (string or signed 64-bit integer; `SetKey`/`Key::FromIndex`/`Options::WithKey`): same type+key reuses the retained
  widget, refreshes it via `UpdateFrom()` and `OnUpdate()`, and reconciles its children. `TypeId()` returns the
  address of a per-type static tag (`Widget::TypeTag<T>()`), and `IsBuildable()` replaces `dynamic_cast`; neither
  reconciliation nor the widget layer depends on RTTI. Keyed children reorder without unmounting; unkeyed children
  match by position, then the first unmatched unkeyed same-`TypeId()` sibling; removed children unmount and new ones
  mount.
- **Callbacks are adopted by the retained object, never copied from the shell.** `UpdateFrom()` copies only
  non-callback configuration. `OnUpdate()` runs afterwards on the retained widget: the default refreshes a
  declarative `on_click` supplied through `Options` (and clears it when omitted), while callbacks installed directly
  on an instance through `SetOnClick`, a constructor, or `OnMount` stay with that live instance. Derived widgets
  override `OnUpdate()` to rewire their own `this`-capturing callbacks and pair it with `OnMount()` for the first
  wiring. Rebuilding a parent therefore never leaves a retained callback pointing at a destroyed shell.
- **Invalid children are diagnosed, not silently dropped.** Null, self, ancestor, foreign-parent, duplicate and
  cross-domain-key entries, plus children attached to a matched `BuildableWidget` shell (which owns its children
  through `Build()`), are counted in `Widget::InvalidChildAttempts()`/`InvalidChildWarnings()` and mirrored on
  `WidgetTree`. The first rejection logs one WARNING and further warnings are limited to one per
  `Widget::kInvalidChildWarningInterval` (**64**) rejected entries. Debug builds throw `std::invalid_argument`;
  release builds keep the diagnostic and drop only the offending entry. A plain container shell's constructor
  children are adopted and reconciled as before.
- **Build errors fail closed at the tree boundary.** `WidgetTree::Mount()`/`Build()` rethrow in debug builds
  (`BuildErrorsPropagate()` is true). In release builds they catch, latch the first diagnostic in
  `BuildError()`/`BuildErrors()`, log an ERROR, stop that pass, leave the widget queued, and report
  `BuildFailed()`. `PaintErrorBar()` paints the diagnostic strip; `Application::Run` uses it instead of the broken
  tree, stops, and returns nonzero. A later successful pass (or `Unmount()`) clears the latch while the cumulative
  count remains. Duplicate sibling keys still throw before mutation and leave the widget retryable.
- `BuildableWidget` owns its built children (normal `children_` entries); `SetBuiltChild`/`SetBuiltChildren`
  reconcile and ignore invalid or foreign entries. A rebuilt `TextField` keeps its text/cursor unless the new config
  requests different initial text; child State, focus, and animations survive.
- A `StatefulWidget` owns `std::unique_ptr<StateBase>`: mount runs `CreateState`, `InitState`, then the first build.
  `StateBase::SetState` is a no-op unless mounted, owned, and attached; unmount disposes the State, and reattaching
  creates a fresh one.
- **Incremental bounds refresh:** after a dirty layout, `UpdateBounds` visits the dirty spine and only children
  whose absolute bounds changed, **skipping clean subtrees**; `LastLayoutStats()` reports
  `visited`/`skipped_subtrees`. Taitank's cached `LayoutImpl` recomputes the dirty spine, and Lume's selective
  pixel conversion skips clean, unmoved subtrees instead of calling the full-tree `ConvertLayoutResult()`;
  `LayoutNode::LastLayoutStats()` reports `recomputed`/`converted`/`skipped_subtrees`. See section 11.

### 6.3 Input routing, text editing, and semantics
- `PointerEvent::pointer_id` identifies the pointer; **0 is the mouse and adapters currently emit only 0**. Capture
  and click targets are per id (`PointerCapture(id)`, `ClickTarget(id)`); the no-argument forms are mouse views.
- **Down** hit-tests the root, captures the hit target, selects the nearest click-callback ancestor, and bubbles
  until handled. **Move/up** go to that pointer's captured target through a chain pinned with `shared_ptr`. A new
  down cancels only that pointer's gesture.
- On up, that pointer's click target and capture clear, then `OnPointerCancel(const PointerEvent&)` runs on the
  chain. The pointer-aware hook forwards to legacy `OnPointerCancel()` unless the widget tracks another pointer;
  removing or hiding a subtree aborts its gesture.
- **Hover** applies only to uncaptured mouse (id 0) moves: the old target gets `OnHoverEvent(false)`, the new one
  `OnHoverEvent(true)`. A move requests a frame only when painted output changed; down, up, key, and resize always
  do (section 7.1). Hiding, detaching, destroying, or unmounting the hovered subtree clears hover.
- Key events go **only to the tree's focused widget**; `RequestFocus` accepts only mounted focusable widgets and
  `SetFocusable(false)` releases focus. Hiding or removing a subtree clears focus, click target, capture, and hover;
  hidden State stays mounted, detach disposes it.
- `TextField` is single-line: UTF-8 code-point selection (`Shift+arrow`, Ctrl+A, mouse drag), replacement/deletion,
  and horizontal scrolling with caret-following `ScrollOffset()`. IME preedit uses
  `SetPreedit`/`CommitPreedit`/`ClearPreedit` and `KeyEvent` `kPreedit`/`kCommit`; **Win32 maps
  `WM_IME_COMPOSITION`/`WM_IME_ENDCOMPOSITION`**. Preedit leaves `Text()` unchanged until commit; commit replaces a
  selection, fires `on_changed` once, and clears preedit.
- **Semantics is a pull-only snapshot.** `SemanticRole`, `SemanticAction`, `SemanticFlag`, `SemanticNode`, and
  `WidgetTree::Semantics()` expose a flat pre-order snapshot of the mounted visible tree (role, label, value, hint,
  bounds, actions, flags, identity, child indices). It never affects layout, hit testing, or paint; **no OS
  screen-reader bridge or action dispatch is wired** (section 19). Exact widget behavior is in
  [widgets.md](widgets.md).

### 6.4 Callback and resource lifetime
- **Callbacks are snapshotted and the receiver pinned before invocation.** `weak_from_this().lock()` keeps the
  widget alive; `on_click` and `AnimationController::on_update_` are copied locally, so a callback may replace
  itself, remove the widget, or drop the last external reference without invalidating the call. No member is touched
  after the callback returns.
- `TextField::on_changed`/`on_submit` get a view into an owned snapshot of pre-edit text (`SetText` inside cannot
  invalidate it), valid only for that call. `DispatchPointer` pins the ancestor chain and `DispatchKey` pins the
  focused widget; routing state clears before cancel hooks, and no tree member is touched after a callback.
- `Widget` destructors notify the owning tree; detach, hide, and destroy clear routing state. Text and font paths
  are copied into the frame arena while recording, so the render thread never depends on widget string lifetime; the
  in-flight guard (section 7.3) protects the arena until replay finishes.

## 7. Frame pipeline {#7-frame-pipeline}
A frame has ordered phases on the UI thread, then replay and publication on the render thread; sections 7.1 and 7.2
are normative.

### 7.1 UI thread
1. **Drain events** until empty. Resize updates the logical viewport, `dpi_scale_`, root size, and reruns layout;
   down/up, key, and resize request a frame. **Consecutive moves are coalesced per pointer id** and flushed before
   down/up/key/resize; a move requests a frame only when handled or the scene generation advanced. `kError` is
   logged and stops the loop (exit 1); `kStopped` stops it.
2. **Tick animations:** `AnimationScheduler::Tick(delta)` advances running controllers and reports whether any
   advanced.
3. **Resume coroutines:** `CoroutineScheduler::BeginFrame(timestamp)` then `RunReady(256)`. Coroutines may mark
   widgets dirty or call `SetState`, but may not build, lay out, paint, or touch Tgfx.
4. **Build:** `WidgetTree::Build()` runs one pass (at most 1024 builds) before scene sampling, so `SetState` from
   this tick is visible to the paint decision immediately.
5. **Sample and decide:** `FrameGovernor::ShouldPaint` is true for the first frame, a requested frame (input,
   resize, explicit request), an advanced animation, a resumed coroutine, or a changed scene generation; otherwise
   the loop records a skipped frame and waits for the next deadline.
6. **Layout:** `root->Layout(viewport_width, viewport_height)`; the O(1) fast path returns when the tree is clean
   and the viewport is unchanged.
7. **Paint:** `frame->BeginPass(config.command_budget)`, then `PaintContext` and `root->PaintTree(context)`. Text
   and font paths go into the frame's **grow-on-demand text arena**: it starts at **4 KiB**, grows geometrically to
   `Frame::text_arena_limit` (default `Frame::kTextArenaCap`, **16 MiB**), and each growth copies the used prefix
   and repairs earlier views. `DrawText` admits `font_path` + text as one unit: if the arena limit or command budget
   refuses it, nothing is copied, the run is dropped whole, `dropped_text_bytes` counts all text + `font_path`
   bytes, and a budget refusal also increments `dropped_commands`. A `DropWarningLimiter` logs the **first dropped
   frame, then at most one warning per 60 dropped frames**; the loop sums drops into
   `Application::DroppedCommands()`/`DroppedTextBytes()`/`DropWarnings()`.
8. **Submit:** `frame->MarkInFlight()` then `RenderThread::Submit(frame)`. If the command ring is full or the engine
   is stopping, the loop calls `MarkPresented()`, pumps the main thread, yields, and retries next tick **without
   allocating a new frame**.
9. **Wait:** wait for the render thread to finish replaying/submitting frame N and return ownership. This is a
   **replay/GPU-submit barrier, not a display/vsync fence**. Poll `WaitFrame` in **8 ms slices**, pumping the
   platform main loop between slices. The deadline is `Config::replay_timeout_ms` (**default 5000 ms; 0 = no
   deadline**; max 600000; the former `present_timeout_ms` / `--present_timeout_ms` spelling is removed and the
   CLI rejects it as unknown). If the render thread stops, leave the loop. If the deadline expires while it is
   alive, log whether it began the frame (`HasStartedFrame`: replay/driver stall) or never began it
   (queue/thread stall), stop the loop, set **exit code 1**, record the reason in `Application::LastError()`, and
   leave the frame in flight; it is never replaced or queued again.

At startup, `Run` validates config and root, creates the render thread, loads fonts, mounts and builds the root
once, sizes it from the initial logical viewport, and lays out; the first loop frame is forced.

### 7.2 Render thread
1. **Poll:** pump the native message loop, collapse runs of adjacent pointer moves to the latest position, and
   publish pointer/key events and resize changes.
2. **Acquire:** pop a submitted `Frame`; if none is ready, wait up to **16 ms** on `frame_submitted` so native
   messages and resizes stay responsive.
3. **Replay:** call the plain function `RenderFrame(window, frame)`: begin the frame, replay every command, then
   `EndFrame`, which returns a `BackendStatus`. This is not a coroutine task. `BeginFrame` failure on a non-empty
   client is a `kReplayFailed` status (a zero-area client is a skipped frame); `EndFrame` failures are
   `kNotReady`, `kReplayFailed` (no GPU work recorded), or `kSubmitFailed` (the backend rejected the submit).
4. **Publish:** on success, `MarkPresented()` before releasing `frame_presented` and publishing the advisory
   `FramePresented` event (with its frame number), so the next UI `BeginPass` cannot race the in-flight marker.
   On a backend failure the render thread increments `FramesFailed()`, never `FramesCompleted()`, publishes
   `kError` with the frame number and backend message, faults the engine, and stops; the failed frame stays
   in flight and is never retired as presented.

Completion means replay plus `EndFrame` GPU submit finished; `EndFrame` flushes and submits **without waiting for
on-screen presentation**. `WaitFrame` compares submitted/completed counters, so an already-completed frame can
return true while a stop/fault release never counts. **`RenderThread::Wait()` is unbounded**: no timeout, no
cancellation, no in-process escape. `Stop()` only sets the stop flag and releases semaphores; it cannot interrupt a
thread blocked in a native window or driver call (hung swap, fence, GPU submit). If it never returns, `Wait()` (and
the join, destructor, and `Application::Run` teardown) blocks indefinitely; a wedged driver needs process
termination or an external watchdog.

On exit, the render thread applies `kStop` if running, drains queued frames without presenting, closes the window
(section 5), applies `kFinish`, logs dropped droppable events, clears `Running()`, and publishes `kStopped`.

### 7.3 Frame storage and the in-flight guard
The UI thread owns **one `Frame`** and reuses it after presentation; with at most one frame in flight, the
steady-state frame path allocates neither command storage nor text arena after warm-up.

- `BeginPass` clears commands/text state, reserves a command floor, and grows the arena to the previous high-water
  mark; `PaintContext` calls `PrepareArena()`. `Frame::kTextArenaCap` is **16 MiB**; `Frame::kCommandBudgetDefault`
  equals `Config::kDefaultCommandBudget` (**16384**).
- **`frame->in_flight` is the ownership marker.** `MarkInFlight` asserts reusability; the render thread calls
  `MarkPresented` when replay finishes. `BeginPass` and `PaintContext` refuse an in-flight frame and count
  **`reuse_violations`** instead; debug builds also assert.
- `RenderCommand::text` and `font_path` view the frame's `text_arena`; the frame owns the bytes for the replay and
  `MarkInFlight` protects them until `MarkPresented`.
- No frame slots or pipelining: the ring carries `std::shared_ptr<Frame>` and the UI keeps one outstanding. **A
  missed presentation is fatal**, not a deferred retry.

## 8. Engine state machine
`EngineState` is owned by the render thread and published atomically.

| **State** | **Accepts** | **Rejects** |
| --- | --- | --- |
| `Created` | `Start` (to `Initializing`), `Stop` (to `Stopped`) | everything else |
| `Initializing` | `Stop`, `SurfaceReady` (to `Running`), `Fault` (to `Failed`) | everything else |
| `Running` | `Frame`, `Resize`, `Suspend` (to `Suspended`), `Stop`, `Fault` | `Start` and other commands |
| `Suspended` | `Resume` (to `Running`), `Resize`, `Stop` | everything else, including `Frame` |
| `Stopping` | `Finish` (to `Stopped`) | everything else |
| `Stopped` | nothing (terminal) | everything |
| `Failed` | `Stop` (to `Stopped`) | everything else, including `Frame` and `Resize` |

Rejected commands are logged with command and state and never assert in release builds. Frame submission checks
`Running` in `RenderThread::Submit`. `BeginShutdown` sends `kStop` from `Created`, `Initializing`, `Running`, and
`Suspended` (`Created` -> `Stopped`, others -> `Stopping`); `FinishShutdown` sends `kFinish` from `Stopping`.
`BeginShutdown` leaves `Stopped`/`Failed` untouched; explicit `kStop` on `Failed` reaches `Stopped`.

### Semaphore protocol
Two frame semaphores carry no payload and order nothing alone: **`frame_submitted`** is released after pushing a
frame and acquired when the ring is empty (**16 ms timeout**); **`frame_presented`** is released after replay and
`MarkPresented`, and the UI thread waits on it in **8 ms slices** while polling `WaitFrame`. A release is a **hint,
not a counted event**: the consumer re-reads queues and counters after every wake-up, so extra releases cause at
most one extra iteration.

### Shutdown
1. The UI loop stops submitting, unmounts the `WidgetTree` (cancelling gestures and clearing
   focus/click/capture/hover), calls `RenderThread::Stop()`, and waits while pumping the platform main loop.
2. The render thread stops, discards queued frames without presenting, closes the window in the section 5 order, and
   publishes `kStopped`.
3. The UI thread joins, drains remaining terminal events (including a final `kError` or `kStopped`), and evaluates
   the exit code. Queues and the frame are destroyed only after the join; a frame is never touched by both threads
   at once.

`Application::Run` returns a **nonzero exit code (1)** for a re-entrant call, invalid configuration, null root,
window creation failure, a widget mount/build error, a caught boundary exception, fatal replay timeout, or
engine `kError` (including a backend replay/submit failure). `Application::LastError()` holds the first fatal
diagnostic from the last run. Droppable event loss (moves and frame notices) is logged as a warning and does not
by itself fail the run.

## 9. SPSC queues and backpressure
`SpscRingQueue<T>` is a **runtime-capacity**, lock-free single-producer/single-consumer ring.

- Capacity rounds **up to a power of two** (minimum 2); wrapping is a mask. Head/tail are monotonic counters, so a
  full queue uses every slot; producer and consumer cache the opposite index on separate cache lines.
- `TryPush`, `TryEmplace`, and `TryPop` are the only frame-path operations; they never allocate or block and are
  **conditionally `noexcept` on the element's copy/move/construct**: a throwing element propagates out, the slot stays
  unconstructed or untouched, and indices do not advance; nothrow types keep `noexcept`. Each direction has its own
  queue.

| **Channel** | **Direction** | **Capacity and failure behavior** |
| --- | --- | --- |
| Command ring | UI to render | `shared_ptr<Frame>`; `Config::command_capacity`, default **64** (`render_queue_capacity`). Full: `Submit` returns false; the UI retries the same frame. |
| Control events | render to UI | down/up, keys, resize, error, stopped; `Config::event_capacity`, default **256** (`event_queue_capacity`, min 16). Full: `Push` returns false, the engine transitions to `Failed`, and `Pop` yields one synthesized `kError` (`engine control event queue overflow`) after queued events drain. |
| Droppable events | render to UI | moves and `FramePresented`; fixed capacity **32**. Full: newest event dropped and counted in `DroppedEvents()`; never displaces control events. |

The two event rings share one **global sequence number**, so the consumer yields the lower sequence first and a
later move cannot overtake an earlier control event. Moves and frame notices are advisory; the `frame_presented`
semaphore is authoritative, and `Application::Run` logs dropped counts at exit. `Config::command_budget` (default
**16384**, `command_budget`, min 64) is a **per-frame recording limit, not a queue capacity**; arena/drop accounting
is in section 7.1.

## 10. Render command stream {#10-render-command-stream}
Commands are fixed-size records. Variable text lives in the frame's text arena, referenced by `std::string_view`;
the frame owns those bytes for the replay. Current command set: **`Rect`, `RRect`, `Text`, `Save`, `Restore`,
`ClipRect`**. Only implemented cases exist: no transform, opacity, image, path, or line command, and no
unsupported-command skip counter.

- `PaintContext` owns the recording budget and bounds; `DrawRect`, `DrawRRect`, `DrawText`, `Save`, `Restore`, and
  `ClipRect` append initialized commands; a command past the limit is dropped and counted.
- **Text is copied into the frame arena before recording**; an arena or budget refusal drops that command atomically
  and counts all text + `font_path` bytes. **Opacity is baked into the color alpha**; `PaintContext::Visible` culls
  rects fully outside the viewport.
- **Clipping is opt-in and paint-only** (`SetClipToBounds(true)`); `Button` enables it by default. A clipped widget
  brackets its paint and descendants with `Save` / `ClipRect(Bounds())` / `Restore`; nested clips intersect and
  fully clipped descendants record nothing. `ClipRect` intersects the backend clip stack at replay.
- `HitTestSelf()` lets a widget opt out of being the hit target while keeping children eligible; `Button` returns
  `HasOnClick()`, so a callback-less button is disabled and hit-test transparent. Clipping never affects layout or
  hit testing.
- `Save`/`Restore`/`ClipRect` replay in order in the embedder, which never recomputes layout or calls back into the
  framework. `EndFrame` restores with `restoreToCount`, discarding an unbalanced save. Command expansion is deferred
  (section 19).

## 11. Layout {#11-layout}
Taitank is wrapped by `lume.layout`; no Taitank type appears in exported Lume modules.

- **Each `Widget` owns one `LayoutNode`**, the Taitank root used by `Widget::Layout`; there is no separate
  layout-tree owner.
- **Styles are diffed.** `Widget` caches the last Taitank values, so re-setting an equal value is a no-op.
  `MarkNeedsLayout` dirties the Taitank node, sets the layout flag, advances the scene generation, and propagates
  through the raw parent chain to the root.
- `Widget::Layout(width, height)` calls `AdoptChildren` (cached), returns immediately when the tree is clean and the
  viewport unchanged (**O(1) fast path**, no allocation), else runs Taitank from the root. A first layout or changed
  root constraint forces a full bounds refresh; a dirty in-place change uses incremental `UpdateBounds` (section
  6.2). `Widget::LastLayoutStats()` reports `visited`/`skipped_subtrees`.
- **Incremental Taitank layout and selective conversion.** The wrapped node (`LumeTaitankNode`) runs Taitank's
  cached `LayoutImpl` (which recomputes the dirty spine and reuses clean siblings) and then converts only the
  reached subtrees to the pixel grid instead of calling Taitank's full-tree `ConvertLayoutResult()`. A clean,
  unmoved subtree is skipped as one unit; a recomputed node, a changed converted geometry, or a moved rounding
  origin descends. `LayoutNode::LastLayoutStats()` reports `LayoutStats{recomputed, converted, skipped_subtrees}`
  for the latest `Layout()` call. A root resize recomputes every node whose constraints changed. Taitank's own
  alignment pass can still rewrite the cached positions of a recomputed container's direct children, so those
  children are converted even when their own geometry is unchanged; the clean-subtree skip is what makes a
  localized change independent of unrelated subtree size.
- **`Overflow::kScroll`** marks a layout node as a scroll container: Taitank measures its children without the
  parent's main-axis height bound (for a column, each child keeps its natural height) while the container keeps its
  definite viewport height. `ScrollView` uses this, clips to its own bounds, and applies `-ScrollOffset()` to its
  children through `Widget::ChildContentOffset()`; `UpdateBounds`, paint, semantics, and hit testing all read the
  same shifted absolute bounds. `BeforeChildrenLayout()` clamps the offset after the new content/viewport heights
  are known.
- **Text content and font size feed the measure function and mark layout dirty on `Text`.** `Button` and `TextField`
  paint labels at a fixed layout height, so font-size changes invalidate paint only (`TextField` also resets its
  caret-width cache). The measure callback uses `FontMetrics`; a missing or invalid font falls back to deterministic
  metrics; font sizes are validated before conversion (section 13).
- Layout writes absolute `Bounds` rects read by paint and hit testing. The unchanged-tree paths (idle `Layout`,
  `PaintTree` into a reused `Frame`) do not allocate; a dirty relayout may allocate inside Taitank for flex lines
  and is tracked separately (section 17).

### Coordinate units and DPI {#coordinate-units-and-dpi}
Widget geometry, layout, dispatched pointer coordinates, paint records, and font sizes use **logical DIPs** (96 DPI
units); no widget or layout code applies an implicit DPI scale; the embedder converts at the window boundary.

- `Config::window_width/window_height` are logical DIPs. A 1280x720 request lays out as 1280x720 logical units and
  opens a physical client area of **`round(1280 * DpiScale())` x `round(720 * DpiScale())`** (1920x1080 at 150%,
  2560x1440 at 200%).
- `PlatformWindow` (private adapter) takes logical DIPs in `Create(width, height, title)`, reports physical client
  size through `Width()/Height()`, and exposes `DpiScale()` = physical pixels per logical DIP. **Adapters without
  DPI scaling return 1.0**, so Linux/X11 and the current macOS adapter run in physical pixels.
- On Windows the adapter opts into **per-monitor DPI awareness v2**, computes `GetDpiForWindow()/96`, sizes with
  `AdjustWindowRectExForDpi`, and handles `WM_DPICHANGED` (update scale, adopt the OS-suggested outer rectangle with
  `SetWindowPos`, relayout and repaint).
- `NativeWindow` owns the conversions: `Create` takes logical DIPs; `Width()`/`Height()` are physical pixels;
  `PollEvents` converts raw physical pointers to logical DIPs. `BeginFrame` clears the physical surface and applies
  **one canvas scale of `DpiScale()`**; `Draw*`, `ClipRect`, and `font_size` stay logical and Tgfx maps them to
  physical pixels. `EndFrame` restores with `restoreToCount` and returns a `BackendStatus` (section 7.2).
- `RenderThread` initializes logical `ViewportWidth()/ViewportHeight()` and `DpiScale()` **before `Start()`
  returns**, and publishes `EngineEventType::kResize` whenever physical client size or DPI scale changes.
  `EngineEvent::width/height` are logical DIPs; `dpi_scale` is the factor at that resize. A scale-only change still
  publishes `kResize` and repaints; minimized or zero-sized clients publish nothing.
- `Application` sizes the root from the actual initial logical viewport and each `kResize`;
  **`Application::DpiScale()`** is read-only telemetry or asset-selection input; user code never multiplies
  coordinates by it.

## 12. Coroutines and animation lifetime {#12-coroutines-and-animation-lifetime}
The coroutine model is specified in [coroutines.md](coroutines.md); the architecture-level invariants are:

- Coroutines run **on the UI thread only** and may not block, take a lock, or touch Tgfx; `co_await NextFrame()` is
  the only way a coroutine observes a frame.
- `Task<T>` is lazy and move-only; a default-constructed `Task` has no frame and awaiting it completes with a
  default value. Awaiting a moved-from/released/consumed task or awaiter, or resuming an awaiter before completion,
  increments **`PromiseBase::AwaitViolations()`** and returns `T{}` (or the default value); a default-constructed
  Task does not count.
- **Invalid scheduler resumes increment `CoroutineScheduler::ResumeViolations()` and never mutate wait lists**:
  calls inside another scheduler's `RunReady`, nodes without handle/owner, and nodes parked in `kFrame`/`kTimer`
  (e.g. a timer before its deadline). A valid `Resume` accepts an external waiter (unlinking it) or an
  unqueued/ready node (ready wake-ups coalesce); refused nodes still wake via `BeginFrame` or a later valid
  `Resume`.
- **Invalid waiter registrations fail closed in every build.** `AddFrameWaiter`, `AddTimer`,
  `AddExternalWaiter`, and the internal ready-queue push accept only a null-state (`kNone`) node with a handle.
  A null handle or a node already queued/parked in any list is refused and counted in
  `CoroutineScheduler::WaiterViolations()` without touching any list, the existing state, or the registration
  fields; the original registration still wakes normally. Valid registrations never increment the counter.
- The scheduler is intrusive and **allocation-free after warm-up** for ready, frame, timer, and external waiters.
  Animations use **one controller per animation**, ticked by `AnimationScheduler`, not one coroutine per frame;
  gesture recognizers are state machines (no gesture awaiter yet).
- `AnimationController::Start` starts a new run on a terminal controller. **`Stop` is a terminal cancel** (a no-op
  once already finished): it marks the controller finished and cancelled, wakes every waiter once, skips the
  completion callback, and lets the scheduler remove it next tick; `Wait()` returns immediately when already
  terminal.
- `AnimationScheduler` snapshots controllers before ticking; its destructor and `Clear()` cancel and wake retained
  controllers. Waiters hold a weak scheduler lifetime token; destroying a `CoroutineScheduler` detaches external
  waiters and destroys pending detached roots first, so a retained controller cannot resume a dead promise.

## 13. Text and fonts {#13-text-and-fonts}
v0.2.1 supports **UTF-8 text runs with single-line measurement and simple left-to-right shaping**; interfaces leave
room for HarfBuzz and a fallback chain.

- **The UI thread measures with `FontMetrics` (FreeType); the render thread owns Tgfx typefaces/fonts and draws
  text.** In this Tgfx revision `TextBlob::MakeFrom` maps code points 1:1 with **no HarfBuzz shaping, kerning, or
  ligatures**; `FontMetrics` mirrors it (one advance per code point, no kerning, `size/2` for unmapped code points,
  UTF-8 tail handling, face-ratio line metrics). The metrics cache key uses the **full float bits** of the requested
  size, not a truncated integer.
- `Text` accepts an optional font path; an empty path selects the window default (`Button`/`TextField` always use
  the default). Failed paths are remembered and fall back to the default face or deterministic metrics.
  `Application::Run` calls `FontMetrics::Load(config.font_path)` once; empty paths try `kDefaultFontCandidates`, and
  failure logs a warning and uses fallback metrics.
- **Metrics cache bounds:** **4096 entries**, **128 KiB** of retained key bytes, at most **4096 text bytes** per
  entry. Overflow evicts incrementally (two-generation probation/protected with a small ghost history) until both
  limits hold; longer runs are measured but not cached.
- **Each `Text` caches its own `TextMetrics`.** The cache key is the pair (text, font size, font path) plus the
  current `FontMetrics::Generation()`. Layout measure and paint read the cached value, so an unchanged `Text`
  never calls `FontMetrics::Measure` or hashes its string per frame. `SetText`, `SetFontSize`, and `SetFontPath`
  invalidate only on a real change; `SetColor` does not. `Text::UpdateFrom` goes through those setters.
  `MetricsCacheHits()`/`MetricsCacheMisses()` report reuse and recomputation. A changed default face is detected
  lazily on the next measure or paint through the generation check; painting alone uses the fresh ascent without
  forcing an O(1)-skipped layout pass.
- **Embedder caches:** one typeface per requested path, **including failed paths**, plus shaped `TextBlob`s keyed by
  resolved typeface key, **full float font size**, and text. The blob cache is bounded by **256 entries**, **128
  KiB** of key bytes, and **4096 text bytes** per run, with the same incremental eviction and ghost history. Long
  runs are shaped but not retained; an unresolved typeface draws nothing; caches clear when the window closes.
- **Font sizes are logical DIPs and must be finite within `[1, 4096]`.** Invalid sizes are rejected before any
  float-to-integer conversion, use deterministic fallback metrics in layout, and are neither cached nor
  shaped/drawn. No fallback chain or bidirectional shaping exists (section 19).

## 14. Error handling
- **Framework APIs report failure through return values, not exceptions**: `CreateConfig` returns `nullptr`;
  `ConfigError`/`ValidateConfig` report config problems; `RenderThread::Start`/`Submit` and
  `LayoutNode::InsertChild` return `bool`; `Application::Run` returns a nonzero exit code. `SpscRingQueue` throws
  `std::invalid_argument` only for a capacity above its maximum; configured capacities are validated before
  construction. Duplicate sibling keys and invalid child attachments throw `std::invalid_argument` before mutation
  in debug builds; a throwing build re-queues. Release builds latch widget build errors at the tree boundary
  (`BuildFailed()`, section 6.2) instead of letting them terminate the process.
- `Task` promises terminate on an unhandled exception; code that can fail across a coroutine boundary should return
  a status value instead of throwing.
- **Configuration is validated at two boundaries:** `CreateConfig` rejects invalid command-line values, logs the
  reason, and returns null (usage errors exit 2); `ValidateConfig` checks a directly constructed `Config`;
  `Application::Run` validates config and root and returns 1 on failure. Ranges are in section 15.
- **Faults fail closed.** A fault (control-event overflow, window creation failure, surface initialization failure,
  or a `BackendStatus` replay/submit failure) moves the engine to `Failed`, surfaces a `kError`, and stops accepting
  frames; release builds do not `std::abort`. A failed frame incremented `FramesFailed()` and is never counted as
  completed. **Debug builds assert invariants**; release builds use counters and defined fallbacks.
- **A replay timeout is fatal, not a deferred frame:** the UI stops, returns 1, records `Application::LastError()`,
  and never allocates a replacement frame for a frame the render thread may still own. An in-flight
  `BeginPass`/`PaintContext` leaves the previous pass intact and increments `reuse_violations`; off-thread
  `WidgetTree` calls increment `ThreadViolations()`. `NativeWindow::EndFrame()` reports submit/replay failure through
  `BackendStatus` (`BackendErrorCode` + message) rather than returning void.
- **Top-level application failures paint a diagnostic.** `WidgetTree::PaintErrorBar()` renders a latched widget
  build error as a bottom strip; `Application::Run` paints that strip (or an equivalent diagnostic bar for a
  caught exception, engine error, or timeout) in a fresh error frame and returns nonzero. Build and caught
  exception failures are recorded in `Application::LastError()`.
- **Command-budget overflow, text-arena overflow, and droppable-event loss are counted and logged** (warnings
  rate-limited, section 7.1). Control-event overflow faults the engine and surfaces a synthesized `kError`;
  droppable loss never fails the run by itself.

## 15. Public API sketch
The root module `lume` re-exports the stable surface; internals remain importable for tests but are not the
compatibility contract. Current `Config` fields and defaults:

```cpp
namespace lume {
struct Config {
  std::string window_title{"Lume"};
  std::uint32_t window_width{1280};   // logical DIPs
  std::uint32_t window_height{720};   // logical DIPs
  std::uint32_t target_fps{60};
  std::uint32_t max_frames{0};        // loop ticks; 0 = unlimited
  std::size_t command_capacity{64};   // command ring; flag render_queue_capacity
  static constexpr std::size_t kDefaultCommandBudget = 16 * 1024;
  std::size_t command_budget{kDefaultCommandBudget};
  std::size_t event_capacity{256};    // control event ring
  static constexpr std::uint32_t kDefaultReplayTimeoutMs = 5000;
  std::uint32_t replay_timeout_ms{kDefaultReplayTimeoutMs};  // 0 = no deadline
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

  // Blocks the calling thread, which becomes the UI thread.
  auto Run(std::shared_ptr<Widget> root) -> int;  // 1 on invalid input, build/engine error, or timeout
  void AddAnimation(std::shared_ptr<AnimationController> controller);
  void Schedule(Task<void> task);
  void Stop();
};
}  // namespace lume
```

`Application` also exports read-only telemetry: `SubmittedFrames()`, `SkippedFrames()`, `DroppedCommands()`,
`DroppedTextBytes()`, `DropWarnings()`, `LastError()`, and `DpiScale()`; `FrameGovernor` and `DropWarningLimiter`
are exported from `lume.app`. Widgets are mutable nodes with strong children and weak parents; `Widget::Options` and `Build()`
factories configure them. `Key`, `ReconcileChildren`, `BuildWidgets()`/`BuildChildren()`, and `UpdateFrom()`
implement retention (section 6.2); see [widgets.md](widgets.md).

Runtime flags, parsed by `mcpplibs.cmdline`:

| **Flag** | **Config field** | **Default and validated range** |
| --- | --- | --- |
| `target_fps` | `target_fps` | **60**; `1..1000` |
| `max_frames` | `max_frames` | **0** (unlimited); counts loop ticks, not painted frames |
| `render_queue_capacity` | `command_capacity` | **64**; `2..1048576` |
| `command_budget` | `command_budget` | **16384**; `64..16777216` |
| `event_queue_capacity` | `event_capacity` | **256**; `16..1048576` |
| `replay_timeout_ms` | `replay_timeout_ms` | **5000**; `0` (unlimited) to `600000` |
| `font_path` | `font_path` | empty; platform candidates apply |

Window identity and size are set by application code on the `Config` returned by `CreateConfig`, not by flags.
`--help`/`--version` exit 0; usage errors print to stderr and exit 2; semantic range errors are logged by
`CreateConfig` and return null.

## 16. Build, packaging, and CI/CD
The package builds with **mcpp 2026.12.18.1** (CI pin; `mcpplibs.os` 0.4.14 needs mcpp >= 2026.12.13.1 and reaches
openkal 0.27.1): `mcpp build`, `mcpp test`, and `scripts/bench.sh` (`mcpp test --profile release`). Artifacts and
backend support: [packaging.md](packaging.md), [backends.md](backends.md).

### Build program and thirdparty
- `build.mcpp` is **modules-first**: it imports `std`, the typed `mcpp` API, and `mcpplibs.os` (no C headers or raw
  directive strings). Platform selection uses `mcpplibs::os::is_windows`/`is_linux`/`is_macos`; `LUME_*` overrides
  use `mcpplibs::os::env::get`; the root comes from `mcpp::manifest_dir()`. `tools/mcpp-os-link` is a build-only
  helper for an upstream mcpp Windows link-flag quirk.
- **`mcpp.toml` sets `dialect_cxxflags = ["-fno-rtti"]`**, so the precompiled `std` BMI, every library TU, and every
  test TU build without RTTI. Tests downcast with the TypeId-based `lume::test::Cast<T>` helper instead of
  `std::dynamic_pointer_cast`; the library no longer uses `typeid` or `dynamic_cast` in reconciliation.
- **Thirdparty root:** `LUME_THIRDPARTY_DIR`; else the parent directory when Lume is nested at
  `<project>/thirdparty/Lume` and contains `tgfx/include`; else `<package>/thirdparty`. **Install tree:**
  `LUME_INSTALL_DIR`; else on Windows `<thirdparty>/_install-windows` if present, else `<thirdparty>/_install`;
  elsewhere `<thirdparty>/_install`. A missing `<install>/lib` exits nonzero naming the tree and overrides.
- The platform and backend come from `<install>/lume_backend.txt`. The keyed marker is two lines,
  `platform=<os>` and `backend=<backend>`: `platform` must equal `mcpp::target_os()` (`windows`, `linux`, or
  `macos`) and `backend` must have a bridge on that platform (`windows=opengl/vulkan/d3d12`, `linux=opengl`,
  `macos=opengl/metal`). Missing or duplicate keys, unknown keys or values, and platform/backend mismatches fail
  with a message naming the marker. Absent/empty still means **OpenGL**, and legacy single-line backend names are
  accepted. The marker selects the matching bridge translation unit and link set: only `opengl` links
  `opengl32`, only `d3d12` links `d3d12`/`dcomp`/`d3dcompiler`/`dxgi`, and Vulkan links neither.
  `scripts/check-backend-marker.sh <install-dir|marker-file> <platform> <backend>` is the standalone check.
  `LUME_BACKEND` configures the native stack only; `scripts/build-thirdparty.sh` builds `thirdparty/_install`;
  `LUME_BUILD_DIR`/`LUME_INSTALL_DIR` select other trees.
- **Native thirdparty pins:** `scripts/fetch-backend-deps.sh`, called by `scripts/build-thirdparty.sh` for every
  backend, fetches **FreeType 2.14.3** (`0a0221a1`) from `thirdparty/tgfx/DEPS` into
  `thirdparty/tgfx/third_party/freetype`; Lume has no separate `thirdparty/freetype` submodule. Shader payloads
  (shaderc, SPIRV-Cross, Vulkan-Headers, volk, VulkanMemoryAllocator) are fetched only for non-OpenGL backends.
  That newer FreeType builds cleanly under Apple Clang `-Werror`, so the old Apple `-Wno-error` override for
  `FTPath.cpp` is removed.
- **Taitank sources** compile from `<thirdparty>/taitank/src` when present, else `<package>/taitank-src` (archive
  layout). **Exactly one window adapter** compiles: `platform/win32.cpp`, `platform/linux.cpp`, or
  `platform/macos_bridge.cpp` plus `platform/macos.mm`; `platform/stub.cpp` elsewhere. Adapters are platform-only:
  they return an opaque `PlatformNativeSurface` and never include Tgfx. **Exactly one backend bridge**
  (`src/embedder/tgfx_bridge_<platform>_<backend>.cxx`) plus `tgfx_bridge.cpp` compiles; the common bridge owns
  the compatibility table, validates the surface, and runs Tgfx window creation on the platform window thread.
  `build.mcpp` emits **private** include dirs and link libraries only; Tgfx is an implementation detail.
- The default release archive carries Linux OpenGL in `_install` and Windows MinGW OpenGL in `_install-windows`;
  each variant carries one matching `_install` plus its backend marker.

### Scripts and gates
All scripts are bash except `scripts/emit-xpkg.py` and `scripts/refresh-gitdiagram.py`.

`scripts/check.sh` provides `--fast` (version, ASCII, format), `--tidy`, `--package`, `--sandbox`, and `--all`;
`scripts/bench.sh` is the release budget gate (section 17).

- `format.sh` checks tracked C++/`.mcpp` files; `check-ascii.sh` covers source, scripts, manifests, docs, and CI
  files outside `thirdparty/`. `tidy.sh` lints every tracked `*.cpp`/`*.cppm` or documents an exclusion;
  `LUME_TIDY_DIFF_BASE` maps a diff to affected TUs (`src/**` -> library unity, `tests/<name>.cpp` -> its TU, linted
  adapters -> their TU; shared headers, tooling, workflows, and thirdparty -> full set); `LUME_TIDY_DRY_RUN=1`
  prints the selection and `LUME_TIDY_SHARD=<i>/<n>` shards; no linted TU may print a skip.
- `check-version.sh` checks `mcpp.toml`, `kLumeVersion`, the release-notes heading, `CHANGELOG.md`, and the README
  link. `check-package.sh` fails closed ([packaging.md](packaging.md)); `check-sandbox.sh` exercises the published
  package in a fresh `MCPP_HOME` (isolated `mcpp self env`, `mcpp self doctor`, descriptor and asset SHA-256, GCC
  16.2, `mcpp new` consumer) and reports **SKIP, never a pass**, when the index lacks the version.

### CI and CD
- **`.github/workflows/ci.yml`** triggers on pushes and PRs, a nightly schedule (**daily at 03:17 UTC**), and
  `workflow_dispatch`. Docs-only changes (`**.md`, `docs/**`, `LICENSE`, `.github/ISSUE_TEMPLATE/**`) are skipped on
  push/PR; the schedule always runs. Concurrency cancels an older run per `(event, ref)` group, so nightly and push
  runs of `main` do not cancel each other.
- **`lint`** runs `scripts/check.sh --fast`. **`tidy`** is two parallel shards (`LUME_TIDY_SHARD=0/2`, `1/2`,
  `LUME_TIDY_JOBS=4`) running `scripts/check.sh --tidy`. PRs set `LUME_TIDY_DIFF_BASE` and lint only affected TUs;
  pushes, tags, manual dispatch, and nightly runs use the full set.
- **`build`** calls `.github/workflows/build.yml` (Linux, Windows/MinGW, and macOS arm64 OpenGL): native thirdparty
  (rolling payload after key/SHA-256/layout/marker verification on Linux/Windows, Actions cache fallback, then
  source build), Lume build, `scripts/test.sh`, `scripts/bench.sh`; Linux also runs
  `scripts/check-package.sh`. CD uploads `lume-linux-payload`/`lume-windows-payload`; the macOS leg uploads
  nothing and has no rolling asset (it builds with the Windows/Linux legs because macOS CI was restored once
  FreeType 2.14.3 fixed the Apple Clang `-Werror` failure). The macOS tests are headless (fake-window seam), so
  CGL window presentation is compiled/linked but not exercised.
- **`sandbox-consistency`** (Linux, Windows) runs after pushes to `main`, `v*` tags, and manual dispatch; PRs,
  nightly runs, and CD preflight skip it because the public package cannot exist before publication.
- **`.github/workflows/payloads.yml`** publishes rolling
  `native-{linux-x64-gl,windows-x64-gl,windows-x64-vulkan,windows-x64-d3d12}.tar.zst`, `native-payloads.json`, and
  `SHA256SUMS` on relevant `main` pushes and manual dispatch. Publishes are serialized; only the `publish` job has
  `contents: write`, only on `main`.
- **`.github/workflows/backend-payloads.yml`** is reusable (`workflow_call`, `workflow_dispatch`) and builds the
  Windows Vulkan and D3D12 payloads in isolated `_build-<backend>`/`_install-<backend>` trees, uploading
  `lume-payload-windows-x64-vulkan` and `-d3d12`.
- **`.github/workflows/cd.yml`** runs on `v*` tags and manual dispatch with a tag input; concurrency does not cancel
  in progress. Jobs: `preflight` (version, ASCII, formatting, full tidy), `build` (the reusable matrix with both
  OpenGL payload uploads), `payloads` (Windows Vulkan/D3D12), and `release` (needs all three). `release` requires
  `docs/release-notes/v<tag>.md`; `scripts/package-matrix-release.sh` builds the default combined archive plus
  `-linux-x64-gl`, `-windows-x64-gl`, `-windows-x64-vulkan`, and `-windows-x64-d3d12` archives with
  `release-matrix.json`, the Form A descriptor, and `SHA256SUMS`, which are published. **Linux Vulkan and macOS are
  excluded from the release matrix by design**; macOS OpenGL/CGL is a CI build/test gate only (no released
  payload), and Metal remains experimental and not built in CI.
- **`.github/workflows/gitdiagram.yml`** refreshes the generated Mermaid flowcharts in README and the architecture pages from GitDiagram's
  Markdown twin **daily at 04:23 UTC** and on manual dispatch, committing only when a block changed.
  The block between `GITDIAGRAM:MERMA:START`/`END` is generated; do not hand-edit it.
- **`.github/workflows/docs.yml`** builds the **VitePress** guide (`docs/`, `package.json`, `docs/.vitepress/`) with
  English and Simplified Chinese locales and deploys it to **GitHub Pages** at
  `https://weiwei201906.github.io/Lume/`. It runs on docs/tooling changes, manual dispatch, and **daily at 04:41 UTC**;
  a docs-only push skips the code CI matrix but still rebuilds and deploys the site. The site is the rendered form of
  `docs/`; `docs/style.md` defines its voice and formatting rules.

## 17. Performance budgets
Measured on a 4-core desktop in a release build. The widget benchmark tree has 10k nodes and a 40-level spine; the
text benchmark measures a short ASCII line. `tests/bench_budget.h` restates each row.

| **Path** | **Budget** |
| --- | --- |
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

**Incremental layout** (`tests/test_bench_widget_incremental.cpp`): for the 10k-node, 40-deep tree with one dirty
leaf, the bounds refresh visits **41 widgets and skips 40 clean subtrees**; counts are **independent of clean
subtree size** (128 to 32768 leaves) and enforced deterministically. Lume's own pixel conversion is also
selective (`LayoutNode::LastLayoutStats()`): a clean, unmoved subtree is skipped as one unit after Taitank's
cached `LayoutImpl` recomputes the dirty spine. Taitank's own flex-line allocation and alignment work
remain third-party terms; a recomputed container may rewrite its direct children's cached positions, in which
case conversion visits those children. The 10k-node leaf-dirty row keeps the **<= 5.0 ms** budget.

**Zero-allocation rows:** idle layout, `PaintTree` into a reused `Frame`, and the unchanged-tree frame path
(`test_bench_widget`); frame encode plus replay for 10k commands (`test_bench_frame`); coroutine warm resume
(`test_bench_coroutine`). Widget leaf-dirty layout is **info only** (Taitank rebuilds flex lines).
`tests/bench_alloc.h` counts ordinary and array `new`; over-aligned allocations are not counted.

**Steady state means the unchanged-tree frame path**; allocation counts are comparable in both profiles, so the
zero-allocation checks apply in dev builds too. **An unavailable counter is a failure, not a pass**: a row passes
only when the counter is active and observed zero.

Benchmarks print `name=value` lines with measured value, documented budget, gated budget, CI margin (**5x**, allowed
**2-5x**), and status. `scripts/bench.sh` runs the release profile and fails above the gated budget; plain `mcpp
test` runs the dev profile, prints `status=unoptimized`, and does not fail because -O0 timings are not comparable.
**SPSC and wake-to-frame rows stay design targets measured on demand**; stress tests do not assert timing.

## 18. Testing
Test binaries live under `tests/`. New tests and benchmarks use `tests/test_support.h` (`LUME_CHECK`,
`LUME_CHECK_EQ`, `LUME_TEST`), which prints source location, expression, and values on failure and keeps running
after a failed check; older binaries still use hand-written helpers.

- **Engine, foundation, layout, text, and widgets:** engine states/events, frame pacing and in-flight reuse,
  teardown, config validation; SPSC, scheduler, task, coroutine, animation lifetime; Taitank flex, layout tree,
  coordinate units, incremental layout, text metrics/parity/caches; widget tree, state, keys/reconciliation, build
  factories, dirty propagation, callbacks, button/clip/hover/gesture/multi-pointer/text-field/semantics.
- **DPI and benchmarks:** `test_coordinate_units`, `test_dpi_scaling`, `test_bench_frame`, `test_bench_layout`,
  `test_bench_coroutine`, `test_bench_widget`, `test_bench_text`, `test_bench_widget_incremental`,
  `test_budget_contract`, and `test_fail_closed.sh`; the release profile enforces section 17.

Tests are mcpp test binaries; benchmarks fail with a nonzero exit when a release-profile measurement exceeds the
gated budget. **There is no offscreen render test yet** (section 19).

## 19. Deferred and known limitations
These are **not implemented and not part of the v0.2.1 contract**.

- **Gesture arena and full multi-touch:** one `GestureDetector` tracks one pointer; there is no gesture arena or
  pinch/rotation recognizer, and adapters emit pointer id 0 only (touch/pen ids are not wired). Two detectors can
  already drag simultaneously via per-pointer capture.
- **OS accessibility bridges:** semantics vocabulary and `WidgetTree::Semantics()` exist, but
  UIA/AT-SPI/NSAccessibility bridges, action dispatch, live-region invalidation, and tree sync are not wired.
- **Non-Win32 IME:** Win32 preedit is wired; X11 XIM preedit, macOS marked text, and candidate-window placement are
  not.
- **Incremental layout limits:** Lume's bounds refresh and pixel conversion skip clean subtrees, but Taitank's
  own `LayoutImpl` still walks the dirty spine and its alignment pass may touch a recomputed container's direct
  children. `ScrollView` is vertical and driven by `SetScrollOffset`/`ScrollBy`/drag; there is no wheel event,
  horizontal scrolling, scrollbar, or fling animation yet.
- **Text scope:** single-line UTF-8 only; no Home/End, word motion, clipboard, undo/redo, double-click selection,
  bidi, HarfBuzz shaping, ligatures, kerning, font fallback chain, or multi-line paint.
- **`RenderThread::Wait()` is unbounded:** no timeout or in-process escape; a wedged driver needs process
  termination or an external watchdog.
- **macOS, DPI, and extras:** macOS arm64 OpenGL/CGL builds and runs the headless tests in CI, but real window
  presentation on a macOS host is not exercised and macOS Retina scaling is deferred (effective **1.0**); Linux/X11
  scale detection is deferred too. Linux Vulkan is unavailable in the pinned Tgfx revision, and Windows
  Vulkan/D3D12 and Metal are not CI-runtime-tested ([backends.md](backends.md)).
- **Render scope:** no transform, opacity, image, path, line, or resource-handle commands (only the six in section
  10), no frame slots or pipelining; a missed presentation stays fatal.
- **Offscreen visual smoke tests:** no 64x64 offscreen render test exists yet.
