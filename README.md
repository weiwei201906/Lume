# Lume

Lume is a modern C++23 UI framework with a Flutter-like three-layer
architecture, built as a single [mcpp](https://github.com/mcpp-community/mcpp)
package.

- **Framework**: widgets, a weak-parent tree, Taitank flex layout, paint
  recording, widget registry, gestures, and coroutine-driven animation.
- **Engine**: a two-thread frame pipeline, bounded SPSC command/event rings, a
  semaphore-driven state machine and frame synchronization, and a
  single-threaded coroutine scheduler.
- **Embedder**: native platform window, Tgfx device, surface, input, and
  present. This is the only layer that includes Tgfx.

Lume is designed for predictable frame times: no mutex on the frame path, no
unbounded queues, and an explicit one-frame-in-flight handshake. See
[docs/architecture.md](docs/architecture.md),
[docs/widgets.md](docs/widgets.md), and
[docs/coroutines.md](docs/coroutines.md). The current release is
[v0.1.5](docs/release-notes/v0.1.5.md); the review backlog is tracked in
[docs/audit-2026-12-05.md](docs/audit-2026-12-05.md), backend build
instructions are in [docs/backends.md](docs/backends.md), and package/consumer
instructions are in [docs/packaging.md](docs/packaging.md).

## Status

The vertical slice is functional:

- [x] Package and module skeleton
- [x] Architecture and coroutine design
- [x] SPSC ring, semaphore, task scheduler
- [x] Engine state machine, message loop, frame synchronization
- [x] Win32 native window and Tgfx WGL surface
- [x] Linux/X11 native window and Tgfx EGL surface
- [ ] macOS native window (needs an Objective-C++ shell around CGL/Metal)
- [x] Pointer message pump, hit testing, and click dispatch
- [x] Window resize events and UI relayout
- [x] FreeType-backed CPU text metrics for layout
- [x] Taitank flex layout and base widgets (Widget, Row, Column, Text)
- [x] Widget registry and gflags-backed configuration
- [x] Widget subclassing and typed registration (`Button`, custom cards)
- [x] Animation controllers and a frame ticker
- [x] UI coroutine scheduler with awaitable animation completion
- [x] Tap/drag gesture detector with pointer capture
- [x] Single-line text field with focus and keyboard editing
- [x] Stress benchmarks for queues, frame encoding, coroutines, layout
- [ ] Gesture arena and multi-pointer gestures
- [ ] Offscreen render tests and frame-slot allocation

## Requirements

- mcpp 2026.10.24.1 or newer
- GCC 16 (default toolchain) for the module build
- CMake 3.20 or newer for the native thirdparty build
- Bash (Git Bash on Windows) for the scripts
- clang-format and clang-tidy for the lint gates (Linux CI installs both)

On Windows, set `CC` and `CXX` to the mcpp toolchain binaries if they are not on
`PATH`, and set `CMAKE_MAKE_PROGRAM` to `mingw32-make` if CMake cannot find it.

## Build

```bash
./scripts/bootstrap.sh          # initialize thirdparty submodules
./scripts/build-thirdparty.sh   # build Tgfx and native dependencies once
./scripts/build.sh              # mcpp build
./scripts/test.sh               # mcpp test
./scripts/tidy.sh               # clang-tidy gate
./scripts/format.sh --check     # formatting gate
./scripts/check-ascii.sh        # ASCII-only gate
./scripts/bench.sh              # performance budget gate (release profile)
```

Run the package consumer check (builds the library, publishes a descriptor, and
builds and runs a downstream consumer):

```bash
./scripts/check-package.sh
```

Lume is a library package: applications import `lume` and own their window and
widget tree. See [docs/widgets.md](docs/widgets.md) for the widget API and
[CHANGELOG.md](CHANGELOG.md) for the release history.

Runtime gflags are `target_fps`, `max_frames`, `render_queue_capacity`,
`command_budget`, `event_queue_capacity`, and `font_path`. Window title and size
are set by application code on the `Config` returned by `CreateConfig`.

## Configuration

```cpp
auto config = lume::CreateConfig(&argc, &argv);
config->window_title = "My App";
config->window_width = 960;
config->window_height = 600;
config->target_fps = 120;

lume::Application app(config);
return app.Run(root);
```

## Layout

```
src/
  core/       value types and error vocabulary
  config/     gflags-backed immutable configuration
  foundation/ SPSC rings, semaphores, tasks, scheduler
  render/     command stream and resource handles
  layout/     Taitank wrapper
  text/       FreeType CPU text metrics
  widget/     base Widget, registry, Row/Column/Text/Button modules
  animation/  tickers, controllers, curves (planned)
  gesture/    events, hit testing, recognizers (planned)
  engine/     state machine, message loop, render thread
  embedder/   native window and Tgfx integration
  app/        Application and run()
  lume.cppm   public root
tests/        smoke, correctness, stress, benchmark binaries
docs/         architecture and design notes
thirdparty/   git submodules and native build output
scripts/      bash tooling
```

## Graphics backend

The backend is selected when the native thirdparty is configured:

```bash
LUME_BACKEND=opengl ./scripts/build-thirdparty.sh
```

`opengl` is the default backend; Linux (EGL/X11) is CI-tested, while Windows (WGL) is verified locally.
Windows Vulkan and D3D12 are available through the pinned payload bootstrap:

```bash
LUME_BACKEND=vulkan ./scripts/fetch-backend-deps.sh vulkan
LUME_BACKEND=vulkan ./scripts/build-thirdparty.sh
LUME_BACKEND=vulkan ./scripts/build.sh
```

Both backends were built and smoke-tested locally on Windows with the MinGW
toolchain; the package consumer check exercises the library on native Linux.
D3D12 needs the `dcomp` and `d3dcompiler` import libraries.
The macOS Objective-C++ shell is in `platform/macos.mm` and remains
experimental; see [docs/backends.md](docs/backends.md).

## Conventions

- Google C++ style, 100 columns, clang-tidy clean.
- ASCII only in source, scripts, and documentation.
- Every mutable object has one owning thread.
- Weak pointers are only for cycles and cross-layer handles; ownership is
  always strong and explicit.

## Releases

The project version is declared once in `mcpp.toml` and exposed at runtime as
`lume::kLumeVersion`; gflags' `--version` and the glog startup banner use the
same value. Pushing a `v*` tag runs
[.github/workflows/cd.yml](.github/workflows/cd.yml): it builds the native
stack, runs the tests, produces the mcpp source tarball plus `lume.lua`, uploads
them to the GitHub release, and records a SHA-256 checksum. The generated
`lume.lua` descriptor is prepared for publication as `mcpplibs.lume` in
[`mcpp-index`](https://github.com/mcpplibs/mcpp-index).

## License

GPL-3.0-or-later. See [LICENSE](LICENSE).







