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
[v0.2.1](docs/release-notes/v0.2.1.md); backend build instructions are in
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
- [x] Widget registry and mcpplibs.cmdline-backed configuration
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
- [x] Isolated mcpp sandbox consumer and public-package consistency check
- [x] Sharded parallel clang-tidy and a reusable Linux+Windows build workflow
- [x] Incremental text-cache eviction, O(1) build queue, and allocation-free
      captured pointer dispatch
- [x] One-command local preflight (`scripts/check.sh`) and CONTRIBUTING guide
- [x] Modules-first `build.mcpp` (`import std; import mcpp; import
      mcpplibs.os;`, no C headers or platform macros)
- [x] Runtime flags parsed by `mcpplibs.cmdline`; gflags dependency removed
- [x] Callback-less Buttons are disabled in hit testing; opt-in clip-to-bounds
      painting (`Button` clips by default)
- [x] Text metrics mirror Tgfx's advance model; font-size cache keys use full
      float bits
- [x] Grow-on-demand 16 MiB text arena, bounded drop warnings, configurable
      presentation timeout, single command-budget default
- [x] Deterministic coroutine/ring-queue contract violations instead of
      assert-only aborts
- [x] Rolling native payload prerelease (`native-linux-x64-gl.tar.zst`,
      `native-windows-x64-gl.tar.zst`) for CI and external `LUME_INSTALL_DIR`
- [x] Differential PR clang-tidy with nightly full coverage, run cancellation,
      and docs-only CI skips
- [x] Distinct issue forms for bug, feature, performance, DevEx, docs, and
      questions
- [x] Linux (EGL) and Windows (MinGW/WGL) OpenGL payloads in the release archive
- [ ] Gesture arena and multi-pointer gestures
- [ ] Offscreen render tests

## Architecture

Interactive diagram: [GitDiagram - weiwei201906/Lume](https://gitdiagram.com/weiwei201906/lume).

The architecture overview below is fetched dynamically from GitDiagram's
current diagram for this repository:

[![Architecture diagram of weiwei201906/Lume](https://gitdiagram.com/weiwei201906/lume/diagram.png)](https://gitdiagram.com/weiwei201906/lume?utm_source=readme&utm_medium=picture)

GitDiagram draws this picture from the repository's file tree, README, and
sampled source files. It does not watch every push: after architecture changes,
open the interactive page and use **Regenerate** so GitDiagram redraws from the
latest code. The image URL above then serves the new picture without a README
edit; GitHub proxies and caches hotlinked images, so the change can lag in the
GitHub render. Click the picture to open the interactive, current view. The
diagram is an AI-generated overview; use
[docs/architecture.md](docs/architecture.md) and the source for the normative
details.

### Detailed flowchart

The Mermaid flowchart below is refreshed from GitDiagram's Markdown twin
(`https://gitdiagram.com/weiwei201906/lume.md`) by the scheduled
`.github/workflows/gitdiagram.yml` workflow. After using **Regenerate** on
GitDiagram, run `python3 scripts/refresh-gitdiagram.py` (or dispatch the
workflow) to pull the new detailed flowchart into this block. The dynamic
picture above is the compact overview; this is the detailed, clickable
flowchart.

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
## Requirements

- mcpp 2026.12.18.1 or newer (`mcpplibs.os` 0.4.14 needs mcpp >= 2026.12.13.1;
  CI pins 2026.12.18.1)
- GCC 16 (default toolchain) for the module build
- CMake 3.20 or newer for the native thirdparty build
- Bash (Git Bash on Windows) for the scripts
- clang-format and clang-tidy for the lint gates (Linux CI installs both)

CI runs the build, tests, and release benchmark budgets on Linux and on
Windows/MinGW (MSYS2 MINGW64); Linux CI also runs the lint gates, clang-tidy,
and the package consumer check. Pull requests use differential clang-tidy: only
translation units affected by the diff run (`src/**` runs the library unity TU,
`tests/<name>.cpp` runs that test TU, a linted `platform/*.cpp` adapter runs its
TU; tidy tooling, shared headers, and thirdparty changes fall back to the full
set). Full clang-tidy coverage runs on pushes to main and `v*` tags, manual
dispatch, CD preflight, and the nightly schedule (daily at 03:17 UTC). Native
thirdparty installs normally come from the `native-rolling` prerelease assets
(verified by key/SHA-256/layout), with the Actions cache and a source build as
fallbacks; `payloads.yml` refreshes them from main. Documentation-only pushes
and pull requests (`**.md`, `docs/**`, `LICENSE`, issue templates) skip CI;
newer runs for the same ref cancel the previous run (scheduled and push runs use
separate concurrency groups). A post-merge `sandbox-consistency` job (Linux and
Windows, plus manual `workflow_dispatch`) runs `scripts/check-sandbox.sh`: it
initializes a fresh isolated mcpp home, checks `mcpp self doctor`, verifies the
public mcpp-index descriptor and release asset SHA-256, then runs
`mcpp new` + `mcpp add weiwei201906.lume@<version>` + `mcpp build` + `mcpp run`
in that sandbox. If the public index does not yet carry the current version the
job reports SKIP; it never falls back to a path dependency. See
[.github/workflows/ci.yml](.github/workflows/ci.yml).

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
./scripts/check.sh --all        # local preflight for all gates
```

`scripts/check.sh --fast`, `--tidy`, `--package`, and `--all` wrap the gates
above; `--tidy` generates the glog header a fresh checkout needs.
`LUME_TIDY_DIFF_BASE=origin/main ./scripts/tidy.sh` lints only the translation
units affected by the committed diff; add `LUME_TIDY_DRY_RUN=1` to print the
selection without invoking clang-tidy. With the variable unset, every TU runs
(the default for local runs, main pushes, and releases).
See [CONTRIBUTING.md](CONTRIBUTING.md) for prerequisites and when to run which
gate.

Run the package consumer check (requires a clean working tree; builds the
library, creates the source archive with `scripts/make-source-archive.sh`, verifies the SHA-256 independently, and
builds and runs a headless downstream consumer):

```bash
./scripts/check-package.sh
```

### Rolling native payloads

CI, CD, and external users can skip the native thirdparty source build by
downloading the rolling payload for Linux x64 or Windows x64 from the
[`native-rolling`](https://github.com/weiwei201906/Lume/releases/tag/native-rolling)
prerelease. Each archive contains a top-level `_install/` directory:

```bash
mkdir -p /tmp/lume-native
curl -L -o /tmp/lume-native/native-linux-x64-gl.tar.zst \
  https://github.com/weiwei201906/Lume/releases/download/native-rolling/native-linux-x64-gl.tar.zst
zstd -dc /tmp/lume-native/native-linux-x64-gl.tar.zst | tar -xf - -C /tmp/lume-native
export LUME_INSTALL_DIR=/tmp/lume-native/_install
./scripts/build.sh
```

Windows users download `native-windows-x64-gl.tar.zst`, `native-windows-x64-vulkan.tar.zst`, or `native-windows-x64-d3d12.tar.zst` (MinGW GCC 16.2, x64); `native-payloads.json` keeps `linux`/`windows` for OpenGL and adds `windows-vulkan`/`windows-d3d12`.
Extracting into a checkout's `thirdparty/` restores `thirdparty/_install`
directly, so `LUME_INSTALL_DIR` is then unnecessary. `native-payloads.json`
records the source commit, payload key, compiler, CMake version, submodule
revisions, and each asset's SHA-256/size; `SHA256SUMS` covers both payloads and
the manifest. These are rolling, cache-like assets replaced in place on relevant
main pushes, not versioned releases: compare the manifest's compiler, CMake, and
submodule fields with your environment, and fall back to
`scripts/build-thirdparty.sh` if they do not match. CI accepts a payload only
when its key matches and verifies the SHA-256 and layout, otherwise it falls
back to the guarded Actions cache and a source build.

Lume is a library package: applications import `lume`, configure the window, and
own their widget tree. `Application` owns a `WidgetTree` for the root passed to
`Run`; tests can mount a `WidgetTree` directly. See
[docs/widgets.md](docs/widgets.md) for the widget API and
[CHANGELOG.md](CHANGELOG.md) for the release history.

Runtime flags, parsed by `mcpplibs.cmdline`, are `target_fps`, `max_frames`,
`render_queue_capacity`, `command_budget`, `event_queue_capacity`,
`present_timeout_ms` (default 5000 ms, 0 = no deadline), and `font_path`.
`--help` and `--version` print and exit 0; usage errors print a message and exit
2; value-range checks still report `ConfigError` from `CreateConfig`. Window
title and size are set by application code on the `Config` returned by
`CreateConfig`.

## Configuration

```cpp
auto config = lume::CreateConfig(&argc, &argv);
config->window_title = "My App";
config->window_width = 960;
config->window_height = 600;
config->target_fps = 120;
config->present_timeout_ms = 5000;  // 0 = wait without a deadline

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
  config/     cmdline-backed immutable configuration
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

Windows Vulkan and D3D12 were smoke-tested locally with the MinGW toolchain;
CD now builds their native payloads in `backend-payloads.yml` and publishes
per-platform/per-backend archives. The default archive carries OpenGL native
trees for Linux and Windows/MinGW (`thirdparty/_install` and
`thirdparty/_install-windows`); variant archives
(`weiwei201906.lume-<version>-linux-x64-gl.tar.gz`,
`-windows-x64-gl`, `-windows-x64-vulkan`, `-windows-x64-d3d12`) each carry one
matching `thirdparty/_install` and select it through `lume_backend.txt`.
Extract a variant and set `LUME_INSTALL_DIR=<extracted>/thirdparty/_install` if
building from a separate checkout. The package consumer check exercises the
library on native Linux. D3D12 needs the `dcomp` and `d3dcompiler` import
libraries. The macOS Objective-C++ shell is in `platform/macos.mm` and remains
experimental; macOS and Linux Vulkan are excluded from the artifact matrix.
See [docs/backends.md](docs/backends.md).

## Conventions

- Google C++ style, 100 columns, clang-tidy clean.
- ASCII only in source, scripts, documentation, and commit messages.
- Every mutable object has one owning thread.
- Weak pointers are only for cycles and cross-layer handles; ownership is
  always strong and explicit.

## Releases

The project version is declared once in `mcpp.toml` and exposed at runtime as
`lume::kLumeVersion`; cmdline's `--version` (bare version) and the glog startup
banner use the same value. Pushing a `v*` tag runs
[.github/workflows/cd.yml](.github/workflows/cd.yml). A `preflight` job must
pass first: version consistency, ASCII, formatting, and clang-tidy
(`scripts/check.sh --tidy`). A reusable Linux+Windows build workflow then runs
the native builds, tests, release benchmarks, and the Linux package consumer
check; a Windows failure stops the release. Its legs upload the Linux and
Windows OpenGL payloads. A `backend-payloads` job builds the Windows Vulkan and
D3D12 native payloads; `release` needs preflight, build, and backend payloads,
requires `docs/release-notes/v<version>.md` (there is no CHANGELOG fallback),
and runs `scripts/package-matrix-release.sh`. It publishes the default
`weiwei201906.lume-<version>.tar.gz` with both OpenGL payloads plus the
per-platform/per-backend variants (`-linux-x64-gl`, `-windows-x64-gl`,
`-windows-x64-vulkan`, `-windows-x64-d3d12`), the Form A
`weiwei201906.lume.lua` descriptor for the default archive,
`release-matrix.json`, and `SHA256SUMS`. macOS and Linux Vulkan are excluded by
design. The default archive remains the mcpp-index package; variant users pick
the matching archive and point `LUME_INSTALL_DIR` at its
`thirdparty/_install`. The Form A descriptor is prepared for publication in
[`mcpp-index`](https://github.com/mcpplibs/mcpp-index) under the package identity
`weiwei201906.lume`; `scripts/check-package.sh` independently verifies the
tarball digest and fails closed during the Linux build leg. Release notes are
required and are used as the GitHub release body. After the matching mcpp-index
PR is merged, run the `sandbox-consistency` workflow (or push to main) to
verify the public package in an isolated mcpp home; a version not yet in the
index is reported as SKIP, not as a pass.

## License

GPL-3.0-or-later. See [LICENSE](LICENSE).
