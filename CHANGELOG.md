# Changelog

All notable changes to Lume are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/); versions use
[Semantic Versioning](https://semver.org/spec/v2.0.0.html).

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

