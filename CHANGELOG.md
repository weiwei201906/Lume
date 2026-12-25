# Changelog

All notable changes to Lume are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/); versions use
[Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added

- `ScrollView`: vertical scroll container with natural-height Taitank content,
  viewport clipping, clamped `SetScrollOffset`/`ScrollBy`, shifted bounds for
  paint and hit testing, and drag-to-scroll that cancels the pending click.
  `LayoutNode::SetOverflow(Overflow::kScroll)` exposes the layout foundation.
- Release-build widget build-error boundary: `WidgetTree::BuildFailed()`,
  `BuildErrors()`, `BuildError()`, `PaintErrorBar()`, and
  `Application::LastError()`; `Run` paints the error bar and returns nonzero.
- RTTI-free reconciliation via `Widget::TypeId()`/`TypeTag<T>()` and
  `IsBuildable()`; callback adoption in `OnUpdate()` keeps `[this]` callbacks on
  the retained widget; invalid child entries are counted and warned about.
  `mcpp.toml` enables `-fno-rtti` for the `std` BMI, library, and tests; test
  downcasts use the `TypeId`-based `lume::test::Cast<T>` helper.
- `BackendStatus`/`BackendErrorCode`, fallible `NativeWindow::EndFrame()`, and
  `RenderThread::FramesFailed()`; engine `kError` carries the failing frame
  number and backend message. `EngineEvent::frame_number` now survives the
  droppable `FramePresented` queue.
- Incremental Taitank conversion: `LayoutNode::LastLayoutStats()` reports
  `recomputed`/`converted`/`skipped_subtrees`, and clean unmoved subtrees are
  skipped instead of running Taitank's full-tree `ConvertLayoutResult()`.
- `Text` caches its `TextMetrics` per widget
  (`MetricsCacheHits()`/`MetricsCacheMisses()`), so unchanged paints do not
  hash the string through `FontMetrics::Measure`.
- `CoroutineScheduler::WaiterViolations()` counts refused duplicate/null waiter
  registrations in every build instead of relying on `assert`.
- Platform-only adapters expose opaque `PlatformNativeSurface`; new
  `tgfx_bridge_*` translation units own Tgfx window creation behind a fixed
  backend compatibility table. `lume_backend.txt` accepts keyed
  `platform=<os>` / `backend=<backend>` lines (legacy single-line backends are
  still read) and triggers per-backend link libraries.

### Changed

- **Breaking:** `Config::present_timeout_ms` / `kDefaultPresentTimeoutMs` and
  the `--present_timeout_ms` flag are renamed to `replay_timeout_ms` /
  `kDefaultReplayTimeoutMs` / `--replay_timeout_ms`. The deadline covers
  replay/GPU submit, not on-screen presentation, and there is no fence. The old
  field and flag are removed.
- `EndFrame()` is fallible and returns `BackendStatus`; a replay/submit failure
  fails the engine and stops instead of counting the frame as completed.

## [0.2.1] - 2026-12-20

### CI and packaging

- CD publishes per-platform/per-backend archives:
  `weiwei201906.lume-<v>-linux-x64-gl.tar.gz`,
  `...-windows-x64-gl.tar.gz`, `...-windows-x64-vulkan.tar.gz`, and
  `...-windows-x64-d3d12.tar.gz`, each with its matching `thirdparty/_install`
  payload and backend marker.
- Add `backend-payloads.yml` for Windows Vulkan/D3D12 payloads; release now
  depends on every backend leg. Default combined OpenGL archive, Form A
  descriptor, `release-matrix.json`, and `SHA256SUMS` are published together.
- Rolling payload assets now include Windows Vulkan/D3D12; OpenGL assets and
  manifest keys are unchanged. `scripts/package-matrix-release.sh` builds all
  archives from one source tree and fails closed on payload/marker mismatches.
- Excluded by design: macOS experimental and Linux Vulkan (no X11 surface in the
  pinned Tgfx revision).

## [0.2.0] - 2026-12-20

### Added

- Keyed retained reconciliation: `Key`, `SetKey`/`Options::WithKey`,
  `BuildWidgets`/`BuildChildren`, `UpdateFrom`, multi-child Build; reused
  children keep State, TextField text/cursor, focus, and animations.
- Hover (`OnHoverEvent`, `WidgetTree::Hovered`, Button hover),
  per-pointer capture/cancel (`pointer_id`), `TextSelection` and mouse/keyboard
  selection, TextField horizontal scrolling, IME preedit (Win32 wired), and
  accessibility semantics snapshot (`SemanticRole/Action/Flag`,
  `WidgetTree::Semantics()`).
- Windows logical-DIP scaling: `GetDpiForWindow`, `WM_DPICHANGED`, physical
  pointer conversion, canvas scale, logical viewport events.
- mcpp 2026.12.18.1 with `mcpplibs.os` in build.mcpp; `tools/mcpp-os-link`
  Windows link-flag helper for the upstream cfg-env bug.

### Changed

- `WidgetTree` owns generation, focus/click/capture/hover and thread ownership;
  off-thread calls are rejected and counted; legacy statics are thread-scoped.
- Incremental bounds refresh with `LayoutStats{visited, skipped_subtrees}`.
- `build.mcpp` uses `mcpplibs.os` platform constants/env access.

### Fixed

- Sandbox gate trusts `mcpp self doctor` for the selected toolchain instead of
  stale `self env`.

### Known limitations

- Gesture arena/multi-touch recognizers, platform touch ids, OS screen-reader
  bridges, non-Win32 IME preedit, Taitank incremental `ConvertLayoutResult`,
  macOS Retina logical scaling, and TextField editing extras remain future work.

## [0.1.9] - 2026-12-19

### Fixed

- Disabled (callback-less) Buttons no longer swallow pointer down/up; add
  `Widget::HitTestSelf()` and opt-in `SetClipToBounds` / `WithClipToBounds`
  paint clipping (Button clips by default).
- Grow the text arena on demand up to 16 MiB, count dropped text+font_path bytes
  atomically, rate-limit drop warnings (first + every 60 dropped frames), and
  expose `Application::DroppedCommands/DroppedTextBytes/DropWarnings`.
- Replace the fixed 256 ms presentation wait with `Config::present_timeout_ms`
  / `--present_timeout_ms` (default 5000 ms, 0 = unlimited) and report whether a
  stalled frame began replay.
- Mirror Tgfx's text advance model in `FontMetrics` (no kerning/GSUB, exact
  pixel size, unmapped code points, full-float cache keys) and add render parity
  tests.
- Make coroutine/ring-queue contract violations deterministic with
  `ResumeViolations`/`AwaitViolations` counters and conditional `noexcept`;
  throwing T propagates with queue state unchanged.
- Unify the command-budget default in `Config::kDefaultCommandBudget` and
  document the unbounded `RenderThread::Wait()` contract.

### CI and tooling

- Publish rolling native payloads (`native-linux-x64-gl.tar.zst`,
  `native-windows-x64-gl.tar.zst`, manifest and SHA256SUMS) to `native-rolling`;
  build.yml verifies key/SHA-256/layout and falls back to cache/source.
- Lint only diff-affected TUs on pull requests (`LUME_TIDY_DIFF_BASE`); full
  tidy remains on main/tags/manual/CD and the nightly schedule.
- Cancel superseded CI runs per ref and skip docs-only changes.

### Known limitations

- Element/key reuse (L-01), global state (L-10), incremental layout (L-11), and
  input/accessibility gaps are v0.2.0 epics (#57, #65, #66, #71).
- Windows DPI scaling (L-07, #69) and `mcpplibs.os` (#55, needs mcpp pin >=
  2026.12.13.1) remain open.

## [0.1.8] - 2026-12-19

### Fixed

- Snapshot `AnimationController::on_update_` before invocation; callbacks may
  clear or replace themselves safely.
- Pass owned pre-edit text snapshots to `TextField::on_changed` and
  `on_submit`, so a callback that calls `SetText` can read its argument.
- Converge all non-terminal engine states at shutdown through
  `BeginShutdown`/`FinishShutdown`, including `kSuspended`.
- Create the macOS Tgfx surface through a synchronous main-thread platform
  hook; window and surface creation both run on AppKit's main thread.

### Performance and CI

- Unhandled pointer moves no longer force a full frame.
- Text-blob and font-metrics caches evict incrementally instead of clearing.
- Build deduplication is O(1) and captured pointer dispatch avoids per-event
  vector allocations for common depths.
- `scripts/tidy.sh` uses a bounded worker pool and reports per-TU wall time;
  thirdparty includes use `-isystem`.
- CI/CD share a reusable Linux+Windows build workflow; releases depend on
  Windows build/tests, and the Windows payload comes from that matrix.
- Thirdparty builds use available parallelism and a keyed install-tree cache.
- Add `scripts/check.sh` local preflight and `CONTRIBUTING.md`.
- Remove dead `BuildChain` fallback and `RetainCocoaObject`; make missing
  install trees, unknown backend markers, stale release archives, and an
  unavailable allocation counter fail closed.
- Add issue forms for performance, developer experience, documentation, and
  questions; improve the bug/feature forms and triage label.
- Rewrite `build.mcpp` modules-first: typed `import mcpp;` directives,
  `mcpp::target_os()` and `mcpp::manifest_dir()`, no C headers or platform
  macros. `mcpplibs.os` migration tracked in #55 (mcpp pin constraint).
- Replace gflags with `mcpplibs.cmdline` 0.7.0 for runtime flags; remove the
  gflags submodule, native build block, link archives, and header setup; keep
  glog. Help/version exit 0 and usage errors exit 2.

### CI

- Add a `sandbox-consistency` job (Linux and Windows) that runs the published
  package in an isolated mcpp home, checks `mcpp self doctor`, verifies the
  public descriptor and release asset SHA-256, and builds/runs a fresh consumer.
- Add `workflow_dispatch` and document the post-merge SKIP behavior.

## [0.1.7] - 2026-12-19

### Fixed

- The release archive now includes both the Linux native tree and a Windows
  MinGW native tree (`thirdparty/_install-windows`); `build.mcpp` selects the
  Windows tree on Windows. A clean Windows `mcpp add weiwei201906.lume` project
  now builds and runs instead of linking Linux archives.
- Added a CD job that builds the Windows payload with the mcpp MinGW GCC 16.2
  toolchain and packs it into the same release archive.
- `package-release.sh` accepts `PYTHON` and validates each platform payload.
## [0.1.6] - 2026-12-18

A widget-architecture, safety, and tooling iteration on top of v0.1.5. See
[docs/release-notes/v0.1.6.md](docs/release-notes/v0.1.6.md) for the full
summary and known limitations.

### Added

- Per-root `WidgetTree` owning focus, click target, pointer capture, and
  production pointer/key dispatch, with mount/unmount lifecycle cleanup.
- `BuildableWidget`, `StatelessWidget`, `StatefulWidget`, `StateBase`, and
  `State<W>`: a thin state layer with coalesced rebuilds, disposal on unmount,
  and no keyed reconciliation.
- `Widget::Options`, `Children(...)`, and typed `Build()` factories for `Row`,
  `Column`, `Spacer`, `Text`, `Button`, and `TextField`. `Options::With...`
  methods are `const` and return a modified copy, so a base value is reusable.
- `SetFontSize` on `Text`, `Button`, and `TextField`; equal-value setters are
  idempotent no-ops. `TextField::SetText` still notifies `on_changed` when the
  text is unchanged.
- `tests/test_support.h` (`LUME_CHECK`, `LUME_TEST`), `tests/test_bench_widget.cpp`,
  and a budgeted `tests/test_bench_text.cpp`.
- `scripts/check-version.sh`, a CD preflight job, and a Windows/MinGW CI job.
- Release notes are required by CD; package assets and the Form A descriptor
  use the namespaced `weiwei201906.lume` identity.

### Changed

- `Application::Run` builds stateful trees before sampling scene generation and
  returns nonzero on invalid configuration/root, engine errors, and fatal
  presentation timeouts.
- Frame reuse is guarded: one in-flight `Frame` is never touched while the
  render thread owns it, and a presentation timeout is fatal instead of
  allocating a replacement frame.
- `LayoutNode::InsertChild` returns success/failure and rejects out-of-range
  indexes, measured parents, duplicates, and ancestor cycles.
- The render thread replays with a plain `RenderFrame` function; frame storage
  is a single reused `Frame` with per-frame text arena and command budget.
- Control events and droppable events use separate bounded channels; control
  overflow faults the engine, while pointer moves and frame notices are
  droppable and counted.
- Package release assets are namespaced; `check-package.sh` fails closed and
  verifies SHA-256 independently.
- Format, ASCII, and clang-tidy coverage widened; the macOS CI job was removed
  because the pinned Tgfx revision fails Apple Clang `-Werror` and the adapter
  is not verified on macOS.

### Fixed

- Callback owners are pinned and callbacks snapshotted across reentrant
  callbacks; pointer dispatch pins the full ancestor chain.
- Native windows close after Tgfx resources on every render-thread exit path.
- Font metrics and embedder typefaces are cached per path, text caches are
  bounded by entries and bytes, and font sizes are validated before conversion.
- Animation waiters and `Task<T>` awaiters are safe under scheduler teardown,
  terminal `Stop`, and default/moved-from tasks.
- Frame command budget, ring capacities, and directly constructed `Config`
  values are validated; `Application::Run` drains terminal events after the
  render thread joins.

## [0.1.5] - 2026-12-06

### Changed

- Remaining `#elif defined(...)` branches use C++23 `#elifdef`.
- `build.mcpp` drops an unused include and keeps mutable filesystem paths
  where `filename()` requires them.
- No API, behavior, or module-list change.

## [0.1.4] - 2026-12-06

### Changed

- The Linux release archive embeds the OpenGL native install tree and Taitank
  sources, so a clean consumer can build the library without external
  `LUME_THIRDPARTY_DIR`/`LUME_INSTALL_DIR` setup.
- Added a minimal namespaced consumer fixture to the mcpp-index test set.
- `Text` accepts a per-widget font path; the embedder caches typefaces and
  shaped text runs by path.
- `target_fps` and `max_frames` are unsigned gflags and `uint32_t` fields.

## [0.1.3] - 2026-12-06

### Changed

- Removed `examples/` and the `lume_calendar` binary; Lume is library-only.
- Camera/units: widget, layout, pointer, and font-size values are physical
  device pixels; high-DPI scaling remains a documented open decision.
- Added embedder TextBlob cache, high-water frame buffers/arena, packed RGBA8
  render commands, paint-dirty frame skipping, lossless control-event channel,
  pointer-move coalescing, overflow counters, shared text baselines, and a
  cache-line-separated SPSC ring.
- clang-tidy now discovers all tracked sources; release benchmarks enforce the
  documented budgets with a 5x margin and count steady-state allocations.
- CD publishes namespaced mcpp assets and a normalized Form A descriptor.

## [0.1.2] - 2026-12-06

### Fixed

- Detach surviving children from a destroyed layout parent.
- Bound a missed frame presentation to a fatal error instead of queuing frames.
- Count and log command/text-budget overflow.
- Share one text baseline rule across Text, Button, and TextField.
- Coalesce pointer moves inside one UI drain.
- Separate immutable SPSC ring fields from the consumer cache line.
- Publish namespaced mcpp assets and a Form A descriptor from CD.

## [0.1.1] - 2026-12-05

### Added

- Windows Vulkan and D3D12 Tgfx backends, pinned shader payload bootstrap,
  MinGW prelude, and backend install trees.
- macOS Objective-C++ window shell with CGL/OpenGL and Metal/CAMetalLayer
  branches, module bridge, and main-thread pump.
- Frame text arena, save/restore/clip render commands, and compact
  `RenderCommand`.
- Win32 IME result handling and Linux XIM input.
- Nearest-handler click routing and weak-only parent links after adoption.
- Engine error text and dropped-event reporting.
- Coroutine frame size-class deallocation checks.
- Performance pass: cached-adoption idle layout, allocation-free text cache
  hits, reusable poll and animation buffers, and transparent-paint skipping.

### Changed

- Calendar example renamed from `examples/demo.cpp` to
  `examples/calendar.cpp`; binary target is `lume_calendar`.
- Render replay runs as a plain function instead of a coroutine task.
- Surface, text-run, and Paint objects are reused across frames.
- Windows DPI and Win11 caption colors are applied.

### Fixed

- Animation completion callback use-after-free.
- Frame-buffer reuse race after a presentation timeout.
- UTF-8 text editing and frame text lifetime.
- Scheduler re-entry and engine transition errors.
- Button/ancestor click propagation.

## [0.1.0] - 2026-12-05

### Added

- Flutter-like `lume` module layering: core, config, foundation, render,
  layout, text, widget, gesture, animation, engine, embedder, app.
- Taitank flex layout with width, height, min/max, margin, padding, grow,
  shrink, basis, direction, wrap, justify, align, align-self, and visibility.
- FreeType-backed text metrics for layout.
- Widget registry with heterogeneous string lookup and typed registration.
- `Row`, `Column`, `Text`, `Button`, `TextField`, `Spacer`, and
  `GestureDetector`.
- Pointer capture, tap and drag gestures, keyboard focus, and text editing.
- Coroutine scheduler, animation controllers, and awaitable animation waits.
- Bounded SPSC frame/event queues, semaphore-driven frame synchronization, and
  a render-thread state machine.
- Win32 + WGL and Linux/X11 + EGL window adapters with resize events.
- Frame command buffer reuse and non-owning text commands.
- calendar example application.
- Stress benchmarks for frame encoding, coroutines, and layout.
- Linux CI for build/tests, clang-format, ASCII, and clang-tidy.

### Fixed

- Win32 client area now matches the requested layout size.
- Win32 window title is applied explicitly; dark title bar and icon are set.
- Calendar columns use zero flex basis so day cells align.
- Layout invalidation propagates through the weak parent chain.

### Known limitations

- Vulkan/D3D12 backend dependencies are not vendored; OpenGL is the verified
  backend.
- macOS window adapter is a stub.
- Gesture arena and multi-pointer gestures are not implemented.
