# Changelog

All notable changes to Lume are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/); versions use
[Semantic Versioning](https://semver.org/spec/v2.0.0.html).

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
- Calendar demo application.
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
