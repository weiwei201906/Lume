# Packaging

Lume is published as a single mcpp package named `lume`, version `0.1.1` in
`mcpp.toml`. It is a source package: a consumer declares a dependency, mcpp
resolves the package into the build, and the release asset is a source tarball
produced by `mcpp publish`. The native graphics stack (Tgfx and its vendored
libraries) is not part of the package and is built separately before Lume's
modules are compiled.

This page covers:

- what the package contains;
- how the release tarball is produced and built;
- how a downstream mcpp project declares the dependency;
- how each graphics backend is configured;
- the limitations of v0.1.1;
- the release checklist for v0.1.1.

Backend support and verified backend runs are documented in
[backends.md](backends.md); release history is in
[CHANGELOG.md](../CHANGELOG.md). The package requires mcpp 2026.10.24.1 or
newer, GCC 16, and CMake 3.20 or newer for the native stack.

## What the package contains

`mcpp.toml` declares one library target and one program target:

| Manifest entry | Value |
| --- | --- |
| `[package] name` | `lume` |
| `[package] version` | `0.1.1` |
| `[package] standard` | `c++23` |
| `[package] license` | `GPL-3.0-or-later` |
| `[package] repo` | `https://github.com/weiwei201906/Lume` |
| `[lib] path` | `src/lume.cppm` |
| `[targets.lume]` | `kind = "lib"` |
| `[targets.lume_calendar]` | `kind = "bin"`, `main = "examples/calendar.cpp"` |
| `[build] include_dirs` | `["src"]` |
| `[build] cxxflags` | `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion` |

`lume` is the library target and its interface root is the module `lume`;
downstream code imports `lume`. `lume_calendar` is the calendar example program
used for smoke runs; it is built by `mcpp run lume_calendar` and is not part of
the library interface.

### Modules

`mcpp.toml` does not list modules. `[lib] path` names the interface root, and
mcpp derives the module set from the units it reaches; the descriptor that
`mcpp publish` emits lists 26 modules. In this checkout the emitted set is:

- Root: `lume`.
- Core and configuration: `lume.core`, `lume.config`.
- Foundation: `lume.foundation`, `lume.foundation.ring_queue`,
  `lume.foundation.scheduler`, `lume.foundation.semaphore`,
  `lume.foundation.task`.
- Render, layout, and text: `lume.render`, `lume.layout`, `lume.text`.
- Widgets: `lume.widget`, `lume.widget.row`, `lume.widget.column`,
  `lume.widget.text`, `lume.widget.button`, `lume.widget.text_field`,
  `lume.widget.spacer`, `lume.widget.defaults`.
- Animation and gestures: `lume.animation`, `lume.gesture`.
- Engine, embedder, and application: `lume.engine`, `lume.engine.render`,
  `lume.engine.state`, `lume.embedder`, `lume.app`.

The root module `lume` re-exports twelve modules: `lume.core`, `lume.config`,
`lume.foundation`, `lume.render`, `lume.layout`, `lume.text`,
`lume.widget.defaults`, `lume.animation`, `lume.gesture`, `lume.engine`,
`lume.embedder`, and `lume.app`. `lume.widget.defaults` re-exports the
concrete widget modules and provides `RegisterDefaultWidgets()`. The other
modules are importable, but `src/lume.cppm` states that only the re-exported
surface is the compatibility contract.

### Source archive layout

The archive is produced by `git archive` from the committed tree, so it holds
the tracked repository at `HEAD`:

```text
lume-0.1.1/
  .clang-format, .clang-tidy, .gitattributes, .gitignore, .gitmodules
  .github/workflows/ci.yml
  CHANGELOG.md, LICENSE, README.md
  build.mcpp, mcpp.toml
  docs/
  examples/calendar.cpp
  platform/platform.h
  platform/win32.cpp
  platform/linux.cpp
  platform/macos.mm
  platform/macos_bridge.cpp
  platform/stub.cpp
  scripts/
  src/lume.cppm
  src/<layer>/*.cppm
  src/<layer>/*.cpp
  tests/
  thirdparty/CMakeLists.txt
  thirdparty/shims/
  thirdparty/stubs/
```

The nine native dependencies listed in `.gitmodules` (`thirdparty/tgfx`,
`taitank`, `freetype`, `pathkit`, `skcms`, `concurrentqueue`, `highway`,
`gflags`, `glog`) are git submodules: their contents are not in the archive.
The archive carries the `.gitmodules` entries and the Lume-owned files under
`thirdparty/`, but none of the submodule sources. The extracted archive is also
not a git repository, so `scripts/bootstrap.sh` and
`scripts/build-thirdparty.sh` cannot obtain the submodules on their own.
Source builds must supply the native stack separately (see
[Current limitations](#current-limitations)).

### The build program

`build.mcpp` is a build program that mcpp compiles and runs before the module
build. It contributes the native include paths, defines, link inputs, and
platform sources:

- It resolves the thirdparty root from `LUME_THIRDPARTY_DIR`, else `../` when
  Lume sits at `<project>/thirdparty/Lume`, else `<package>/thirdparty`.
- It resolves the native install prefix from `LUME_INSTALL_DIR`, else
  `<thirdparty>/_install`. If `<install>/lib` is missing it prints
  `warning: lume: thirdparty is not built; run scripts/build-thirdparty.sh
  before building Lume` and contributes nothing.
- It adds `<install>/include`, `<thirdparty>/taitank/src`, and
  `<package>/platform` as include directories.
- It reads `<install>/lume_backend.txt` and defines the matching
  `LUME_BACKEND_*` and `TGFX_USE_*` macros; OpenGL is the fallback when the
  file is absent or empty.
- It adds `<install>/lib` as a link search path and links `tgfx.a`,
  `liblume_pathkit.a`, `liblume_skcms.a`, `liblume_hwy.a`, `libfreetype.a`,
  `libgflags_static.a`/`libgflags.a`, and `libglog.a`. For every backend other
  than OpenGL it also links the SPIRV-Cross archives and
  `libshaderc_combined.a`.
- It compiles the Taitank `.cc` files directly into the library, and compiles
  exactly one window adapter: `platform/win32.cpp` on Windows,
  `platform/linux.cpp` on Linux, `platform/macos_bridge.cpp` with
  `platform/macos.mm` on macOS, and `platform/stub.cpp` elsewhere.
- It appends the platform link libraries (Win32, X11/EGL/GLESv2, or the macOS
  frameworks) and, on MinGW, the
  `-Wl,--allow-multiple-definition` workaround that `build.mcpp` documents.

## Building from the release tarball

### Generating the tarball

On a clean working tree:

```bash
mcpp publish --dry-run
```

With mcpp 2026.10.24.1 this command was verified to:

- require a clean git working tree; `--allow-dirty` skips that check;
- archive the committed `HEAD` tree with `git archive`. Uncommitted changes are
  not included even with `--allow-dirty`, so commit the version bump first;
- write `target/dist/weiwei201906.lume-0.1.1.tar.gz` and `target/dist/weiwei201906.lume.lua`;
- print the archive's SHA-256 and the next steps (tag the commit, upload the
  tarball to a GitHub release, open a `mcpp-index` pull request);
- exit 0 without uploading anything.

`mcpp emit xpkg` prints the same package descriptor without packaging
(`mcpp --help`); it was not exercised here.

### The release asset

The emitted descriptor maps all three platforms (`linux`, `macosx`, `windows`)
to the same source archive:

```text
https://github.com/weiwei201906/Lume/releases/download/v0.1.1/weiwei201906.lume-0.1.1.tar.gz
```

The descriptor's `sha256` is the hash of the archive built from the committed
`HEAD`. Generate it from the tagged commit and record the value the dry run
prints; do not copy a hash from this page.

### Building and running from the archive

The archive needs a built native thirdparty tree. It carries `scripts/` and
`.gitmodules`, but not the submodule contents, and an extraction is not a git
repository, so `scripts/bootstrap.sh` cannot initialize the submodules from the
archive alone. Take the native tree from a git checkout or point at a prebuilt
install tree (see [Backend builds](#backend-builds)):

```bash
tar -xzf weiwei201906.lume-0.1.1.tar.gz
cd lume-0.1.1
export LUME_THIRDPARTY_DIR=/path/to/Lume/thirdparty
export LUME_INSTALL_DIR=/path/to/Lume/thirdparty/_install
mcpp build
mcpp run lume_calendar -- --max_frames=120
```

Verified in this checkout on Windows/MinGW with an OpenGL install tree: the
extracted archive configured and built with `mcpp build` (exit 0, "Finished dev
[unoptimized + debuginfo]"), and `mcpp run lume_calendar -- --max_frames=2`
built the `bin` target, reported "render thread running at 1100x760", and
exited 0. `mcpp build` compiled the library target in that probe; the program
target is built by `mcpp run lume_calendar`.

Without a native tree the build fails after the warning quoted above. The
verified failures are the missing dependency headers, for example
`taitank.h` (`src/layout/layout.cpp`), `tgfx/core/Canvas.h`
(`src/embedder/embedder_common.cpp`), and `FT_FREETYPE_H`
(`src/text/font_metrics.cpp`).

### Installing

mcpp has no separate install step for a package; a dependency is built inside
the consuming project's build and its artifacts stay in the build tree. The
only install step in this repository is the `cmake --install` that
`scripts/build-thirdparty.sh` runs for the native stack, which installs into
`<LUME_INSTALL_DIR>` (default `thirdparty/_install`) with `lib/`, `include/`,
and `lume_backend.txt` at its root.

The v0.1.1 release asset is a source build, not a prebuilt binary
distribution. If a prebuilt library interface is needed, `mcpp pack --help`
describes a library pack as "an interface + prebuilt binaries"; that path is
illustrative here and is not used by this release.

## Using Lume from a downstream mcpp project

`mcpp.toml` declares no namespace, so the package resolves under mcpp's default
namespace `mcpplibs`. `mcpp add` looks the package up as `(mcpplibs, lume)`, and
the index descriptor the dry run emits is the file `pkgs/w/weiwei201906.lume.lua` of
`mcpp-index`, which matches that identity.

### From a package index

The accepted command form is:

```bash
mcpp add lume@0.1.1
```

`mcpp add --help` shows only `[ns.]pkg@ver` plus `--dev`, and an exact version
is required. At the time of writing this command is parsed correctly and then
fails with `package 'lume' not found in any configured index` and
`tried: (mcpplibs, lume)`, because v0.1.1 has not been published to an index.
Until the index pull request in the release checklist lands, treat this
dependency form as illustrative.

`mcpp add` has no local-path or git form in this mcpp version. Both
`mcpp add ../Lume` and `mcpp add https://github.com/weiwei201906/Lume.git` were
refused with `package version required: ... (M2 supports exact-version only)`.
Use a manifest entry instead; the two forms below are supported by mcpp.

### Local path

```toml
[dependencies]
lume = { path = "../Lume" }
```

Verified with `mcpp build --configure-only --offline` and with a full
`mcpp build` in a scratch consumer project: mcpp ran Lume's `build.mcpp`,
compiled the `lume` modules, and finished with exit 0 when
`LUME_THIRDPARTY_DIR` and `LUME_INSTALL_DIR` pointed at a built OpenGL tree.

### Git URL

```toml
[dependencies]
lume = { git = "https://github.com/weiwei201906/Lume.git", tag = "v0.1.1" }
```

Verified with a local git directory as the `git` source and tag `v0.1.1`:
mcpp cloned it during configure (`Cloning <path> (tag = v0.1.1)`). Fetching the
public GitHub URL was not exercised here; the form is the one the package
descriptor names as its repository.

### Native dependencies of a source dependency

A `path` or `git` dependency is a source build of Lume in the consumer's build.
Lume's `build.mcpp` looks for the thirdparty root at `LUME_THIRDPARTY_DIR`, at
`../` when the package sits at `<project>/thirdparty/Lume`, or at
`<dependency>/thirdparty`, and for the install tree at `LUME_INSTALL_DIR` or
`<thirdparty>/_install`. A clone without initialized submodules, or without a
built native tree, therefore needs both of these in the consumer's environment:

```bash
export LUME_THIRDPARTY_DIR=/path/to/Lume/thirdparty
export LUME_INSTALL_DIR=/path/to/Lume/thirdparty/_install
```

Without them Lume's `build.mcpp` prints the "thirdparty is not built" warning
and the dependency fails to compile (verified). The backend is taken from
`<LUME_INSTALL_DIR>/lume_backend.txt`, not from a `LUME_BACKEND` variable, so
select the backend by naming the install tree that was configured for it.

## Backend builds

The backend is chosen when the native thirdparty stack is configured, not when
the package is consumed. Tgfx bakes one backend into `tgfx.a` and Lume's
`build.mcpp` reads it back from `<install>/lume_backend.txt`.

| Platform | `LUME_BACKEND` | Status |
| --- | --- | --- |
| Windows | `opengl` | Default; WGL |
| Windows | `vulkan` | Builds and runs with the pinned payloads |
| Windows | `d3d12` | Builds and runs with the pinned payloads |
| Linux | `opengl` | Default; EGL/X11; built and tested in CI |
| Linux | `vulkan` | Refused at configure: no X11 `VulkanWindow` in this Tgfx revision |
| macOS | `opengl` | CGL; experimental adapter shell |
| macOS | `metal` | Explicit opt-in; needs the shader payload; experimental |

`thirdparty/CMakeLists.txt` accepts `auto`, `opengl`, `vulkan`, `d3d12`, and
`metal`; `auto` currently resolves to `opengl` on every platform. It refuses
`vulkan` on non-Apple Unix with a message that the Tgfx revision has no X11
window adapter, refuses `d3d12` outside Windows, and refuses `metal` outside
Apple.

### Variables

`LUME_BACKEND` is read by `scripts/build-thirdparty.sh` and
`thirdparty/CMakeLists.txt`. It selects the backend to configure: `auto`,
`opengl`, `vulkan`, `d3d12`, or `metal`. The resolved value is written to
`<install>/lume_backend.txt`, and `build.mcpp` does not read the variable
itself; it reads that file back.

`LUME_PYTHON` is read by `scripts/build-thirdparty.sh`. It is passed to CMake
as `Python_EXECUTABLE` and `Python3_EXECUTABLE` for shaderc's build-version
generation. Without it the script falls back to `python3` or `python` on
`PATH`, and `thirdparty/CMakeLists.txt` falls back to
`thirdparty/_deps/tools/python/python.exe` when that file exists.

`LUME_BUILD_DIR` is read by `scripts/build-thirdparty.sh` as the CMake build
tree; the default is `thirdparty/_build`.

`LUME_INSTALL_DIR` is read by `scripts/build-thirdparty.sh` as the native
install prefix (default `thirdparty/_install`), and by `build.mcpp`, which
reads `<install>/lume_backend.txt`, `<install>/include`, and `<install>/lib`
from it. Set it when building Lume against a non-default tree.

Two more variables are useful outside those four: `LUME_THIRDPARTY_DIR`
selects the thirdparty root for `build.mcpp`, and `LUME_FORCE_DEPS=1` replaces
existing payload checkouts in `scripts/fetch-backend-deps.sh`.
`LUME_BUILD_JOBS` sets the `--parallel` value of the native build (default 2),
and `LUME_LINUX_INCLUDE`/`LUME_LINUX_LIBDIR` override the Linux host
include/lib directories that `build.mcpp` adds for X11 and EGL.

### Pinned dependency payloads

`scripts/fetch-backend-deps.sh <backend>` fetches the payloads Tgfx expects
inside its own worktree, under `thirdparty/tgfx/third_party`:

- SPIRV-Cross and shaderc for every shader-translating backend;
- Vulkan-Headers, volk, and VulkanMemoryAllocator for `vulkan`;
- glslang, SPIRV-Tools, and SPIRV-Headers for shaderc itself.

Each commit is pinned. The five top-level pins match `thirdparty/tgfx/DEPS` in
this checkout; shaderc's own dependencies follow shaderc's `DEPS` file.
`opengl` and `auto` need no payload and return immediately. Existing checkouts
are reused unless `LUME_FORCE_DEPS=1` is set. `scripts/build-thirdparty.sh`
calls the script automatically for every backend other than `opengl`/`auto`,
so running it separately is only useful to pre-fetch.

For `vulkan`, `d3d12`, and `metal`, `thirdparty/CMakeLists.txt` builds
`shaderc_combined` and the `spirv-cross-*` archives and installs them into
`<install>/lib`; `build.mcpp` links them whenever the recorded backend is not
OpenGL.

### Commands

OpenGL (default) on Windows or Linux:

```bash
./scripts/bootstrap.sh
./scripts/build-thirdparty.sh
./scripts/build.sh
./scripts/test.sh
mcpp run lume_calendar -- --max_frames=120
```

Windows Vulkan:

```bash
LUME_BACKEND=vulkan LUME_PYTHON=/path/to/python.exe \
  LUME_BUILD_DIR=thirdparty/_build-vulkan \
  LUME_INSTALL_DIR=thirdparty/_install-vulkan \
  ./scripts/build-thirdparty.sh
LUME_INSTALL_DIR=thirdparty/_install-vulkan ./scripts/build.sh
mcpp run lume_calendar -- --max_frames=120
```

`LUME_BACKEND` selects the backend while the native stack is configured. The
Lume module build reads the backend back from `<install>/lume_backend.txt`, so
`build.sh` must name the matching tree with `LUME_INSTALL_DIR`; passing
`LUME_BACKEND` to `build.sh` alone does not change what is linked.

Windows D3D12 is the same sequence with `LUME_BACKEND=d3d12`,
`thirdparty/_build-d3d12`, and `thirdparty/_install-d3d12`. D3D12 also needs
the `dcomp` and `d3dcompiler` import libraries: `scripts/build-thirdparty.sh`
locates `libdcomp.a` for MinGW, and `build.mcpp` links `d3d12`, `dcomp`, and
`d3dcompiler` when the recorded backend is D3D12.

macOS is illustrative: the adapter shell in `platform/macos.mm` has not been
compiled or run on a real macOS machine (see [backends.md](backends.md) and the
v0.1.1 release notes), so treat these steps as the intended configuration
rather than a verified run.

```bash
# CGL/OpenGL: LUME_BACKEND=auto resolves to opengl
./scripts/build-thirdparty.sh
./scripts/build.sh

# Metal opt-in
LUME_BACKEND=metal LUME_BUILD_DIR=thirdparty/_build-metal \
  LUME_INSTALL_DIR=thirdparty/_install-metal \
  ./scripts/build-thirdparty.sh
LUME_INSTALL_DIR=thirdparty/_install-metal ./scripts/build.sh
```

## Current limitations

- **Linux Vulkan has no X11 surface.** Tgfx's `VulkanWindow` has Win32,
  Android, and OHOS constructors but no X11 surface constructor, and
  `thirdparty/CMakeLists.txt` refuses `LUME_BACKEND=vulkan` on non-Apple Unix.
  Linux stays on EGL/OpenGL.
- **macOS is experimental.** The Objective-C++ shell, module bridge, and
  main-thread pump exist, but the adapter has not been compiled or run on a
  real macOS machine. CGL render-target creation still runs in the render loop
  and is the remaining risk.
- **A source build must bootstrap the native dependencies.** The archive
  carries `.gitmodules` and `scripts/`, but the nine submodule contents do not
  travel with it and an extraction is not a git repository, so
  `scripts/bootstrap.sh` cannot initialize them from the archive. A source
  build needs either the git repository with its submodules
  (`git clone --recursive`, then `./scripts/bootstrap.sh` and
  `./scripts/build-thirdparty.sh`) or a matching prebuilt install tree named by
  `LUME_INSTALL_DIR`/`LUME_THIRDPARTY_DIR`.
- **The shader payloads are not vendored submodules.** They live inside the
  Tgfx worktree and are fetched by the pinned script, which needs network
  access the first time.
- **No prebuilt binary release.** The v0.1.1 asset is a source archive; every
  consumer compiles Lume from source.
- **The backend matrix is not automated.** GitHub CI builds and tests only the
  OpenGL paths; Vulkan and D3D12 were verified by local runs (see the v0.1.1
  release notes).
- **The archive is not a consumer-facing distribution.** It is the repository
  at `HEAD` minus submodule contents, so it includes `docs/`, `scripts/`,
  `tests/`, and `.github/` as well as the build inputs.

## Release checklist for v0.1.1

- [ ] Confirm `[package] version = "0.1.1"` in `mcpp.toml`, and that
      `CHANGELOG.md` and `docs/release-notes/v0.1.1.md` describe the release.
- [ ] Bootstrap and build the native stack for the release backend:
      `./scripts/bootstrap.sh`, then `./scripts/build-thirdparty.sh`. Repeat
      with `LUME_BACKEND=vulkan` and `LUME_BACKEND=d3d12` and separate
      `LUME_BUILD_DIR`/`LUME_INSTALL_DIR` trees if those backends ship.
- [ ] Run the repository gates: `./scripts/build.sh`, `./scripts/test.sh`,
      `./scripts/tidy.sh`, `./scripts/format.sh --check`, and
      `./scripts/check-ascii.sh` (the gates listed in `README.md`).
- [ ] Smoke-run the example on each shipped backend, for example
      `mcpp run lume_calendar -- --max_frames=3` for Vulkan and D3D12 (the
      v0.1.1 release notes record exit 0 for both).
- [ ] Commit everything and confirm `git status --porcelain` is empty;
      `mcpp publish --dry-run` refuses a dirty tree.
- [ ] Run `mcpp publish --dry-run`, keep `target/dist/weiwei201906.lume-0.1.1.tar.gz` and
      `target/dist/weiwei201906.lume.lua`, and record the printed SHA-256.
- [ ] Extract the tarball and build it against the native tree
      (`LUME_THIRDPARTY_DIR`, `LUME_INSTALL_DIR`), then
      `mcpp run lume_calendar -- --max_frames=120`.
- [ ] Tag and push the release commit:
      `git tag -a v0.1.1 -m "v0.1.1"` and `git push --tags`.
- [ ] Attach `target/dist/weiwei201906.lume-0.1.1.tar.gz` to the GitHub release at
      `https://github.com/weiwei201906/Lume/releases/new?tag=v0.1.1`.
- [ ] Open a pull request to `mcpp-index` adding `pkgs/w/weiwei201906.lume.lua` with the
      contents of `target/dist/weiwei201906.lume.lua`.

## Verification status

The verified commands in this page were exercised with mcpp 2026.10.24.1 on
Windows/MinGW, GCC 16.1.0, and the OpenGL install tree:

- `mcpp publish --dry-run` in a clean copy of the tree: exit 0, and it wrote
  `target/dist/weiwei201906.lume-0.1.1.tar.gz` plus `target/dist/weiwei201906.lume.lua`.
- Archive contents: the tracked tree at `HEAD` (`.github/`, `docs/`,
  `scripts/`, `src/`, `tests/`, `platform/`, `examples/`, the Lume-owned files
  under `thirdparty/`, `LICENSE`, `README.md`, `CHANGELOG.md`, `.gitmodules`);
  the nine submodule contents are absent.
- An uncommitted edit with `--allow-dirty`: not present in the archive, which
  is the committed `HEAD`.
- Building the extracted archive with `LUME_THIRDPARTY_DIR` and
  `LUME_INSTALL_DIR` set: `mcpp build` exit 0.
- Building the extracted archive without a native tree: fails on missing
  `taitank.h`, `tgfx/core/Canvas.h`, and `FT_FREETYPE_H`.
- `mcpp run lume_calendar -- --max_frames=2` from the extracted archive: exit
  0, render thread running at 1100x760.
- `mcpp add lume@0.1.1`: parsed as `(mcpplibs, lume)` and failed only because
  no index carries the package yet.
- `mcpp add <local path>` and `mcpp add <git url>`: refused, exact-version
  package selectors only.
- A downstream `{ path = ... }` dependency: configure and full build with the
  native exports, exit 0.
- A downstream `{ git = ..., tag = ... }` dependency against a local clone:
  cloned and configured.
- Backend marker files in the local trees: `thirdparty/_install` is
  `opengl`, `_install-vulkan` is `vulkan`, `_install-d3d12` is `d3d12`.
- Fresh consumer smoke test: `mcpp new calendar`, a `[dependencies] lume =
  { path = ... }` entry pointing at the **v0.1.1 release tarball**, then
  `mcpp build`: exit 0. Running `calendar.exe --max_frames=3` against the
  D3D12 install tree: exit 0 and the render thread started at 1100x760. The
  native tree was supplied through `LUME_THIRDPARTY_DIR` and
  `LUME_INSTALL_DIR`.
- In-tree package CI (`scripts/check-package.sh`, run by the Lume build job):
  `mcpp publish --dry-run`, Form A descriptor generation, SHA-256 check,
  `mcpp xpkg parse --all-os`, and a downstream consumer build all pass. This
  mirrors the descriptor/consumer checks from `mcpp-index` CI.

Not verified here: publishing to an index, fetching the public GitHub git URL,
and any macOS build. The release asset itself was downloaded and used for the
consumer smoke test above. The Vulkan and D3D12 build and run results are the
ones recorded in the [v0.1.1 release notes](release-notes/v0.1.1.md) and
[backends.md](backends.md).

