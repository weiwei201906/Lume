# Lume

Lume is a modern C++23 UI framework with a Flutter-like three-layer
architecture, built as a single [mcpp](https://github.com/mcpp-community/mcpp)
package. It targets predictable frame times with **no mutex on the frame path**,
**bounded queues**, and an explicit **one-frame-in-flight** handshake.

**Documentation:** [English](https://weiwei201906.github.io/Lume/) |
[Chinese](https://weiwei201906.github.io/Lume/zh/) (built from `docs/` with
VitePress and deployed by CD to GitHub Pages).

## Quick start

Use **mcpp 2026.12.18.1**, **GCC 16.2**, and **CMake 3.20+** on Linux or Windows
(**Git Bash**), or mcpp and CMake on Apple Silicon macOS; see [Requirements](#requirements).

```bash
./scripts/bootstrap.sh          # initialize thirdparty submodules
./scripts/build-thirdparty.sh   # build Tgfx and native dependencies once
./scripts/build.sh              # mcpp build
./scripts/test.sh               # mcpp test
```

FreeType is not a separate submodule: `scripts/fetch-backend-deps.sh`, called by
`scripts/build-thirdparty.sh` for every backend, fetches the revision Tgfx pins
in `thirdparty/tgfx/DEPS` (**FreeType 2.14.3**, `0a0221a1`) into
`thirdparty/tgfx/third_party/freetype`.

See [Build](#build) and [CONTRIBUTING.md](CONTRIBUTING.md); the **current release
is [v0.2.1](docs/release-notes/v0.2.1.md)** (history: [CHANGELOG.md](CHANGELOG.md)).

## Status

**v0.2.1** is functional on **Linux (EGL/X11)** and **Windows/MinGW (WGL)** with
**70 tests** passing. **macOS is CI-tested** with OpenGL/CGL (headless build,
tests, benchmarks) but has no release payload; Metal remains experimental and
is not built in CI.

| Area | Implemented |
| --- | --- |
| **Framework** | Widgets, per-root `WidgetTree` (**per-tree ownership**, **keyed reconciliation**, RTTI-free `TypeId()`), state layer, **`ScrollView`**, Taitank layout, registry, gestures, coroutines |
| **Layout, DPI, input** | **Incremental bounds** (`LayoutStats`), **selective pixel conversion**, **logical-DIP** geometry and fonts, Windows per-monitor v2 scaling, hover, **per-pointer capture**, UTF-8 selection, **TextField scroll**, **Win32-only IME preedit**, pull-only `Semantics()` |
| **Engine and embedder** | Two-thread pipeline, bounded channels, **single in-flight frame** with fail-closed replay timeout, **`BackendStatus` replay errors**, platform/Tgfx bridge split, **per-Text metrics cache**; Win32/X11/CGL Tgfx windows; FreeType metrics (Tgfx's pinned 2.14.3) |

**Known limitations**

- **Pointer scope:** no gesture arena, pinch/rotation, or touch/pen pointer ids
  (adapters emit pointer id **0** only).
- **Accessibility and IME:** no OS screen-reader bridges or semantics action
  dispatch; IME preedit is **Win32-only** (no X11 XIM or macOS marked text).
- **TextField:** single-line only; no Home/End, word motion, clipboard,
  undo/redo, double-click selection, bidi, or shaping.
- **Platforms and layout:** `ScrollView` is vertical and drag/programmatic only
  (no mouse-wheel event yet); Taitank's own dirty-spine layout and alignment
  passes remain third-party work, while Lume's bounds refresh and pixel
  conversion skip clean subtrees; macOS Retina scaling and Linux scale
  detection remain; Windows Vulkan/D3D12 smoke tests stay local; offscreen
  render tests are pending; `RenderThread::Wait()` is unbounded.

## Architecture

Lume has three layers, and only the embedder includes Tgfx: the **Framework**
(widgets, per-root `WidgetTree`, state layer, Taitank layout, paint recording,
gestures), the **Engine** (two-thread frame pipeline, bounded channels, single
in-flight `Frame`, coroutine scheduler), and the **Embedder** (native window,
Tgfx device/surface, input, present, DPI, fonts). [docs/architecture.md](docs/architecture.md)
is normative for layers, frames, lifetimes, and limits; see also
[docs/widgets.md](docs/widgets.md) and [docs/coroutines.md](docs/coroutines.md).

The overview below is fetched dynamically from GitDiagram's current diagram:

[![Architecture diagram of weiwei201906/Lume](https://gitdiagram.com/weiwei201906/lume/diagram.png)](https://gitdiagram.com/weiwei201906/lume?utm_source=readme&utm_medium=picture)

GitDiagram draws this picture from the repository's file tree, README, and
sampled source files. It does **not** watch every push: after architecture
changes, open the interactive [GitDiagram page](https://gitdiagram.com/weiwei201906/lume)
and use **Regenerate** so it redraws from the latest code. The image URL above
then serves the new picture without a README edit, but GitHub proxies and caches
hotlinked images, so the render can lag. Click the picture for the current
interactive view. The diagram is an AI-generated overview; use
[docs/architecture.md](docs/architecture.md) and the source for normative details.

### Detailed flowchart

The Mermaid flowchart below is the detailed, clickable counterpart to the dynamic
picture above. It is refreshed from GitDiagram's Markdown twin
(`https://gitdiagram.com/weiwei201906/lume.md`) by the scheduled
[.github/workflows/gitdiagram.yml](.github/workflows/gitdiagram.yml) workflow
(**daily at 04:23 UTC**, plus manual dispatch). After **Regenerate** on GitDiagram,
run `python3 scripts/refresh-gitdiagram.py` (or dispatch the workflow) to pull the
new flowchart into this block. **Do not hand-edit** the block between the
markers; the script owns it.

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

| Requirement | Version / note |
| --- | --- |
| `mcpp` / compiler | **2026.12.18.1** or newer (CI pin; `mcpplibs.os` 0.4.14 needs >= 2026.12.13.1), **GCC 16.2** via mcpp's default toolchain |
| Native build and lint | **CMake 3.20+**, **Bash** (**Git Bash** on Windows), **clang-format** and **clang-tidy** |

CI runs on **Linux**, **Windows/MinGW (MSYS2 MINGW64)**, and **macOS arm64**
(Apple Clang, OpenGL/CGL): all three build, test, and enforce release benchmark
budgets; Linux also runs lint, clang-tidy, and `scripts/check-package.sh`.
Pull requests lint only affected TUs; full clang-tidy runs on main/`v*` pushes,
manual dispatch, CD preflight, and **nightly at 03:17 UTC**. Native thirdparty
usually comes from **`native-rolling`** assets on Linux/Windows (key, SHA-256,
layout, and backend verified); macOS has no rolling asset and uses the Actions
cache and a source build. Any miss falls back to a source build. Docs-only
pushes and PRs (`**.md`, `docs/**`, `LICENSE`, issue templates) **skip CI**,
and newer runs for the same ref cancel the previous. See
[.github/workflows/ci.yml](.github/workflows/ci.yml) and
[CONTRIBUTING.md](CONTRIBUTING.md).

## Build

Once the native stack is built (see [Quick start](#quick-start)), run:

```bash
./scripts/build.sh              # mcpp build
./scripts/test.sh               # headless test suite
./scripts/bench.sh              # release performance budgets
./scripts/check.sh --all        # fast, build, test, bench, tidy, package
```

`scripts/check.sh` modes: **`--fast`** (`check-version.sh`, `check-ascii.sh`,
`format.sh --check`), **`--tidy`** (glog header, clang-tidy), **`--package`**
(clean-tree package/consumer), **`--sandbox`** (post-merge public package), and
**`--all`** (fast, build, test, bench, tidy, package). `--tidy` needs initialized
submodules and native headers from `scripts/build-thirdparty.sh`; `--package`
needs a clean Git tree because it packages committed `HEAD`.
`scripts/check-package.sh` builds the library, creates the source archive with
`scripts/make-source-archive.sh`, verifies SHA-256 independently, and runs a
headless downstream consumer.

`LUME_TIDY_DIFF_BASE=origin/main ./scripts/tidy.sh` lints only TUs affected by the
committed diff; see [CONTRIBUTING.md](CONTRIBUTING.md) for tidy selection and the
change-to-gate matrix.

### Rolling native payloads

Download a rolling payload from the [`native-rolling`](https://github.com/weiwei201906/Lume/releases/tag/native-rolling)
prerelease to skip the native source build. Assets: `native-linux-x64-gl`,
`native-windows-x64-gl`, `native-windows-x64-vulkan`, and
`native-windows-x64-d3d12` (`.tar.zst`), each containing a top-level `_install/`:

```bash
curl -L --create-dirs -o /tmp/lume-native/native-linux-x64-gl.tar.zst \
  https://github.com/weiwei201906/Lume/releases/download/native-rolling/native-linux-x64-gl.tar.zst
zstd -dc /tmp/lume-native/native-linux-x64-gl.tar.zst | tar -xf - -C /tmp/lume-native
LUME_INSTALL_DIR=/tmp/lume-native/_install ./scripts/build.sh
```

Extracting into a checkout's `thirdparty/` restores `thirdparty/_install`, so
`LUME_INSTALL_DIR` is then unnecessary. `native-payloads.json` records the source
commit, payload key, compiler, CMake version, submodule revisions, and asset
SHA-256/size; `SHA256SUMS` covers all payloads and the manifest. These are
**rolling, cache-like assets replaced in place** on relevant main pushes, not
versioned releases: compare the manifest with your environment, and fall back to
`scripts/build-thirdparty.sh` on a mismatch.

## Configuration

```cpp
auto config = lume::CreateConfig(&argc, &argv);
config->window_title = "My App";
config->window_width = 960;
config->window_height = 600;
config->target_fps = 120;
config->replay_timeout_ms = 5000;  // replay/submit deadline; 0 = no deadline
lume::Application app(config);
return app.Run(root);
```

Lume is a library package: applications import `lume`, configure the window, and
own their widget tree. `Application` owns a `WidgetTree` for the root passed to
`Run`; tests can mount a `WidgetTree` directly. Runtime flags are parsed by
**`mcpplibs.cmdline` 0.7.0**:

| Flag | Default | Meaning |
| --- | --- | --- |
| `target_fps` | **60** | target frame rate (1..1000) |
| `max_frames` | **0** | stop after N frames; **0 = until the window closes** |
| `render_queue_capacity` | **64** | frames the UI-to-render command ring holds (2..2^20) |
| `command_budget` | **16384** | per-frame render command limit (64..2^24) |
| `event_queue_capacity` | **256** | control events in flight (16..2^20) |
| `replay_timeout_ms` | **5000** | replay/submit deadline; **0 = unlimited**, max **600000** |
| `font_path` | empty | default TTF/OTF; empty uses platform font candidates |

`--help` and `--version` exit **0**; usage errors exit **2**; value-range checks
still report `ConfigError` from `CreateConfig`. Window title and size (logical
DIPs) are set on the returned `Config`. `Application::Run` returns nonzero for an
invalid configuration, null root, re-entrant call, window-creation failure, fatal
replay timeout, widget build error, or engine/backend error; directly constructed
`Config` values are checked with `lume::ValidateConfig`/`lume::ConfigError` before
window creation. `Application::LastError()` returns the first fatal diagnostic
from the last `Run()`.

## Layout

| Path | Contents |
| --- | --- |
| `src/` | `core`, `config`, `foundation`, `render`, `layout`, `text`, `widget`, `animation`, `gesture`, `engine`, `embedder`, `app`; public root `lume.cppm` |
| `platform/` | native Win32, X11, and macOS window adapters |
| `tests/`, `docs/`, `scripts/`, `thirdparty/` | tests and benchmarks; docs; build, lint, and packaging tooling; submodules and native build output |

## Graphics backends

The backend is chosen when the native thirdparty stack is configured, not when
the package is consumed: `LUME_BACKEND` configures the native build, which
records `<install>/lume_backend.txt`; `build.mcpp` reads that marker. `opengl` is
the release-verified default.

| Platform | Backend | Status |
| --- | --- | --- |
| Linux x64 | **OpenGL ES / EGL + X11** | default; CI-tested; default + `linux-x64-gl` archives |
| Windows x64 | **OpenGL / WGL** | default; CI-tested (MinGW); default + `windows-x64-gl` archives |
| Windows x64 | **Vulkan** | CD-built payload; `windows-x64-vulkan` archive; local smoke test |
| Windows x64 | **D3D12** | CD-built payload; `windows-x64-d3d12` archive; local smoke test |
| macOS | OpenGL / CGL, Metal opt-in | CI-tested arm64 OpenGL/CGL build, headless tests and benchmarks; **no release payload**; Metal experimental and not CI |

**Linux Vulkan is unavailable**: the pinned Tgfx revision has no X11
`VulkanWindow`. D3D12 needs the `dcomp` and `d3dcompiler` import libraries;
Windows Vulkan/D3D12 runtime smoke tests remain local. Run
`LUME_BACKEND=opengl ./scripts/build-thirdparty.sh` by default, or
`LUME_BACKEND=vulkan ./scripts/build-thirdparty.sh` (or `d3d12`; both fetch
pinned shader payloads); `LUME_BACKEND` configures only the native stack, so
build Lume against the same tree with `LUME_INSTALL_DIR`. See
[docs/backends.md](docs/backends.md) for separate install trees, payload
variables, and the MinGW shader prelude.

## Releases

The version lives in `mcpp.toml`, is exposed as `lume::kLumeVersion`, and is
reused by `--version` and the glog banner. Pushing a `v*` tag runs
[.github/workflows/cd.yml](.github/workflows/cd.yml): `preflight` (version, ASCII,
format, clang-tidy), the Linux+Windows+macOS build (tests, release benchmarks,
Linux consumer check), `payloads` (Windows Vulkan/D3D12), then `release`, which requires
`docs/release-notes/v<version>.md` (no CHANGELOG fallback) and runs
`scripts/package-matrix-release.sh`. Any failing leg stops the release.

| Artifact | Platform | Backend / payload |
| --- | --- | --- |
| `weiwei201906.lume-<version>.tar.gz` | Linux + Windows | default combined **OpenGL** archive: Linux EGL/X11 in `thirdparty/_install`, Windows MinGW/WGL in `thirdparty/_install-windows`, plus `weiwei201906.lume.lua` |
| `...-linux-x64-gl.tar.gz` | Linux x64 | OpenGL ES / EGL + X11, one `thirdparty/_install` |
| `...-windows-x64-gl.tar.gz` | Windows x64 | OpenGL / WGL, one `thirdparty/_install` |
| `...-windows-x64-vulkan.tar.gz` | Windows x64 | Vulkan, one `thirdparty/_install` |
| `...-windows-x64-d3d12.tar.gz` | Windows x64 | D3D12, one `thirdparty/_install` |

Every release also publishes `release-matrix.json` (version, commit, per-variant
archive name/SHA-256, platform, backend, marker, exclusions) and `SHA256SUMS`
(default archive, four variants, descriptor, matrix). Variant archives embed one
matching `thirdparty/_install` selected via `lume_backend.txt`; set
`LUME_INSTALL_DIR=<extracted>/thirdparty/_install` for a separate checkout.
**macOS and Linux Vulkan are excluded by design.** macOS OpenGL/CGL is CI-tested
but not packaged; Linux Vulkan is unavailable in the pinned Tgfx revision.

The default archive remains the mcpp-index package (`weiwei201906.lume`); its Form
A descriptor is prepared for [`mcpp-index`](https://github.com/mcpplibs/mcpp-index).
Release notes are required and used as the GitHub release body. After the
matching index PR merges, run `sandbox-consistency` (or push to main); a version
not yet in the index reports **SKIP**, not a pass. See [docs/packaging.md](docs/packaging.md).
History: [CHANGELOG.md](CHANGELOG.md), `docs/release-notes/`, and the historical
[v0.1.0 review snapshot](docs/audit-2026-12-05.md).

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md) for setup, the change-to-gate matrix, PR
checks, and Windows caveats. Docs follow [docs/style.md](docs/style.md):
**short, current, and normative where they describe contracts**, with key terms,
defaults, and limits in bold. Conventions:

- **Google C++ style**, **100 columns**, clang-tidy clean.
- **ASCII only** in source, scripts, documentation, and commit messages; LF
  endings with no trailing whitespace.
- Every mutable object has **one owning thread**; ownership is strong and
  explicit, with weak pointers only for cycles and cross-layer handles.
- Run **`./scripts/check.sh --fast`** before pushing; docs-only changes need only
  the fast gate.

## License

**GPL-3.0-or-later**. See [LICENSE](LICENSE).
