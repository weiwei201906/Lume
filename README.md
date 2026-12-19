# Lume

Lume is a modern C++23 UI framework with a Flutter-like three-layer
architecture, built as a single [mcpp](https://github.com/mcpp-community/mcpp)
package.

- **Framework**: widgets, a per-root `WidgetTree`, a thin state layer, a
  weak-parent tree, Taitank flex layout, paint recording, widget registry,
  gestures, and coroutine-driven animation.
- **Engine**: a two-thread frame pipeline, bounded command and event channels, a
  semaphore-driven state machine, a single in-flight frame, and a
  single-threaded coroutine scheduler.
- **Embedder**: native platform window, Tgfx device, surface, input, and
  present. This is the only layer that includes Tgfx.

Lume is designed for predictable frame times: no mutex on the frame path, no
unbounded queues, and an explicit one-frame-in-flight handshake. See
[docs/architecture.md](docs/architecture.md),
[docs/widgets.md](docs/widgets.md), and
[docs/coroutines.md](docs/coroutines.md). The current release is
[v0.1.7](docs/release-notes/v0.1.7.md); backend build instructions are in
[docs/backends.md](docs/backends.md), package/consumer instructions are in
[docs/packaging.md](docs/packaging.md), and the v0.1.0 review snapshot (kept for
history; see the release notes for current state) is in
[docs/audit-2026-12-05.md](docs/audit-2026-12-05.md).

## Status

The vertical slice is functional:

- [x] Package and module skeleton
- [x] Architecture and coroutine design
- [x] SPSC ring, semaphore, task scheduler
- [x] Engine state machine, message loop, frame synchronization
- [x] Single in-flight frame with a fail-closed presentation timeout
- [x] Win32 native window and Tgfx WGL surface
- [x] Linux/X11 native window and Tgfx EGL surface
- [ ] macOS native window (experimental adapter shell; not built in CI)
- [x] Pointer message pump, hit testing, and click dispatch
- [x] Per-root `WidgetTree` for focus, click, capture, and input routing
- [x] Window resize events and UI relayout
- [x] FreeType CPU text metrics and per-path font caches
- [x] Taitank flex layout and base widgets (Widget, Row, Column, Spacer, Text)
- [x] Widget registry and gflags-backed configuration
- [x] Widget subclassing and typed registration (`Button`, custom cards)
- [x] Animation controllers and a frame-driven animation scheduler
- [x] UI coroutine scheduler with awaitable animation completion
- [x] Tap/drag gesture detector with pointer capture
- [x] Single-line text field with focus and keyboard editing
- [x] `StatelessWidget`, `StatefulWidget`, and `State<W>` build layer
- [x] Fluent `Widget::Options`, `Children(...)`, and typed `Build()` factories
- [x] Stress benchmarks for queues, frame encoding, coroutines, layout, widgets,
      and text
- [x] Steady-state allocation checks and documented performance budgets
- [x] Linux and Windows/MinGW CI, release preflight, and package consumer check
- [x] Linux (EGL) and Windows (MinGW/WGL) OpenGL payloads in the release archive
- [ ] Gesture arena and multi-pointer gestures
- [ ] Offscreen render tests

## Requirements

- mcpp 2026.10.24.1 or newer
- GCC 16 (default toolchain) for the module build
- CMake 3.20 or newer for the native thirdparty build
- Bash (Git Bash on Windows) for the scripts
- clang-format and clang-tidy for the lint gates (Linux CI installs both)

CI runs the build, tests, and release benchmark budgets on Linux and on
Windows/MinGW (MSYS2 MINGW64); Linux CI also runs the lint gates, clang-tidy,
and the package consumer check. See [.github/workflows/ci.yml](.github/workflows/ci.yml).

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
./scripts/check-version.sh      # version metadata gate
./scripts/bench.sh              # performance budget gate (release profile)
```

Run the package consumer check (requires a clean working tree; builds the
library, runs `mcpp publish --dry-run`, verifies the SHA-256 independently, and
builds and runs a headless downstream consumer):

```bash
./scripts/check-package.sh
```

Lume is a library package: applications import `lume`, configure the window, and
own their widget tree. `Application` owns a `WidgetTree` for the root passed to
`Run`; tests can mount a `WidgetTree` directly. See
[docs/widgets.md](docs/widgets.md) for the widget API and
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

`Application::Run` returns nonzero for an invalid configuration, a null root, a
re-entrant call, a window-creation failure, a fatal presentation timeout, or an
engine error. Directly constructed `Config` values are checked with
`lume::ValidateConfig`/`lume::ConfigError` before the window is created.

## Layout

```
platform/     native Win32, X11, and macOS window adapters
src/
  core/       geometry, color, input events, value types
  config/     gflags-backed immutable configuration
  foundation/ SPSC rings, semaphores, tasks, scheduler
  render/     command stream, Frame, PaintContext
  layout/     Taitank wrapper
  text/       FreeType CPU text metrics and caches
  widget/     Widget, WidgetTree, state layer, registry, concrete widgets
  animation/  controllers, scheduler, curves
  gesture/    tap/drag gesture detector
  engine/     engine state machine and render thread
  embedder/   native window and Tgfx integration
  app/        Application, FrameGovernor, run()
  lume.cppm   public root
tests/        smoke, correctness, stress, and benchmark binaries
docs/         architecture, widgets, backends, packaging, release notes
thirdparty/   git submodules and native build output
scripts/      build, lint, benchmark, and packaging tooling
```

## Graphics backend

The backend is selected when the native thirdparty is configured:

```bash
LUME_BACKEND=opengl ./scripts/build-thirdparty.sh
```

`opengl` is the default backend; the Linux (EGL/X11) and Windows (WGL) paths
are CI-tested. Windows Vulkan and D3D12 are available through the pinned payload
bootstrap:

```bash
LUME_BACKEND=vulkan ./scripts/fetch-backend-deps.sh vulkan
LUME_BACKEND=vulkan ./scripts/build-thirdparty.sh
LUME_BACKEND=vulkan ./scripts/build.sh
```

Windows Vulkan and D3D12 were built and smoke-tested locally with the MinGW
toolchain and are not part of CI. The release archive carries OpenGL native
trees for Linux and Windows/MinGW (`thirdparty/_install` and
`thirdparty/_install-windows`); Vulkan and D3D12 remain source-build options.
The package consumer check exercises the library on native Linux. D3D12 needs
the `dcomp` and `d3dcompiler` import libraries. The macOS Objective-C++ shell is
in `platform/macos.mm` and remains experimental; macOS has no native payload
and is not built in CI. See [docs/backends.md](docs/backends.md).

## Conventions

- Google C++ style, 100 columns, clang-tidy clean.
- ASCII only in source, scripts, documentation, and commit messages.
- Every mutable object has one owning thread.
- Weak pointers are only for cycles and cross-layer handles; ownership is
  always strong and explicit.

## Releases

The project version is declared once in `mcpp.toml` and exposed at runtime as
`lume::kLumeVersion`; gflags' `--version` and the glog startup banner use the
same value. Pushing a `v*` tag runs
[.github/workflows/cd.yml](.github/workflows/cd.yml). A `preflight` job must
pass first: version consistency (`scripts/check-version.sh`), ASCII, formatting,
clang-tidy, the native Linux build, tests, release benchmarks, and the package
consumer check. A `package-windows` job then builds the Windows MinGW/OpenGL
payload with the mcpp MinGW GCC 16.2 toolchain and uploads it; the release job
needs both jobs. It requires `docs/release-notes/v<version>.md` (there is no
CHANGELOG fallback), builds the Linux stack, downloads the Windows payload into
`thirdparty/_install-windows`, repacks the source archive with both OpenGL
payloads, and publishes namespaced assets: `weiwei201906.lume-<version>.tar.gz`,
`weiwei201906.lume.lua`, and `SHA256SUMS`. The archive carries Linux and Windows
OpenGL payloads; Windows consumers need no `LUME_INSTALL_DIR`, while macOS still
needs its own native tree. The Form A descriptor is prepared for publication in
[`mcpp-index`](https://github.com/mcpplibs/mcpp-index) under the package identity
`weiwei201906.lume`; `scripts/check-package.sh` independently verifies the
tarball digest and fails closed during preflight. Release notes are required and
are used as the GitHub release body.

## License

GPL-3.0-or-later. See [LICENSE](LICENSE).
