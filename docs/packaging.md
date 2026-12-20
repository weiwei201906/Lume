# Packaging

Lume is published as one mcpp package: name `lume` in namespace
`weiwei201906`, so its package identity is `weiwei201906.lume`. The manifest
version is `0.2.1` in `mcpp.toml`. Lume is a library-only source package with one
library target: a consumer declares a dependency, mcpp resolves the package
into the build, and the release asset is a source tarball.

The default release archive embeds two native OpenGL payloads and Taitank
sources: `thirdparty/_install` for Linux and `thirdparty/_install-windows` for
Windows MinGW. Per-platform/per-backend variant archives each embed one matching
`thirdparty/_install` (`linux-x64-gl`, `windows-x64-gl`, `windows-x64-vulkan`,
`windows-x64-d3d12`). A clean consumer can build Lume without bootstrapping the
native stack; `build.mcpp` selects the tree from `lume_backend.txt`. macOS has
no embedded payload and still needs its own native install tree.

This page covers:

- what the package contains;
- the release pipeline and its CD preflight;
- the package consumer check;
- how a downstream mcpp project declares the dependency;
- how each graphics backend is configured;
- current limitations and the release checklist.

Backend support is documented in [backends.md](backends.md); release history is
in [CHANGELOG.md](../CHANGELOG.md). The package requires mcpp 2026.12.18.1 or
newer (the pin; `mcpplibs.os` 0.4.14 needs mcpp >= 2026.12.13.1 through openkal
0.27.1), GCC 16, and CMake 3.20 or newer for the native stack.

## What the package contains

`mcpp.toml` declares one library target and no program target:

| Manifest entry | Value |
| --- | --- |
| `[package] name` | `lume` |
| `[package] namespace` | `weiwei201906` |
| package identity | `weiwei201906.lume` |
| `[package] version` | `0.2.1` |
| `[package] standard` | `c++23` |
| `[package] license` | `GPL-3.0-or-later` |
| `[package] repo` | `https://github.com/weiwei201906/Lume` |
| `[lib] path` | `src/lume.cppm` |
| `[targets.lume]` | `kind = "lib"` |
| `[build] include_dirs` | `["src"]` |
| `[build] cxxflags` | `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion` |

`lume` is the library target and its interface root is the module `lume`;
downstream code imports `lume`. Lume ships no application target.

### Modules

`mcpp.toml` does not list modules. `[lib] path` names the interface root, and
mcpp derives the module set from the units it reaches; in this checkout the set
is 26 modules:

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
`lume.embedder`, and `lume.app`. `lume.widget.defaults` re-exports the concrete
widget modules and provides `RegisterDefaultWidgets()`. The other modules are
importable, but `src/lume.cppm` states that only the re-exported surface is the
compatibility contract.

### Source archive layout

`scripts/package-matrix-release.sh` (used by CD) builds the default combined
OpenGL archive and the four variant archives from one
`scripts/make-source-archive.sh` source archive (`git archive` of committed
`HEAD`; mcpp 2026.12.18.1's publish hashing step is not used), plus the Form A
descriptor, `release-matrix.json`, and `SHA256SUMS`. `scripts/package-release.sh`
remains a standalone helper for the default archive only. The top-level
directory in every archive is `weiwei201906.lume-<version>/`; variant archive
names add `-<platform>-<backend>`. The default archive holds:

```text
weiwei201906.lume-0.2.1/
  .clang-format, .clang-tidy, .gitattributes, .gitignore, .gitmodules
  .github/ (workflows, templates)
  CHANGELOG.md, LICENSE, README.md
  build.mcpp, mcpp.toml
  docs/, scripts/, src/, tests/, platform/, tools/mcpp-os-link/
  thirdparty/
    CMakeLists.txt, shims/, stubs/
    taitank/                 <- full Taitank subtree (with .git removed)
    _install/                <- embedded Linux OpenGL native payload
    _install-windows/        <- embedded Windows MinGW OpenGL native payload
  taitank-src/               <- copy of thirdparty/taitank/src
```

The archive carries two install trees, both built by
`scripts/build-thirdparty.sh` with the OpenGL backend:

- `thirdparty/_install/` is the Linux OpenGL payload:
  - `lib/`: `tgfx.a`, `libfreetype.a`, glog, PathKit, skcms, and
    Highway archives;
  - `lume_backend.txt`: the backend marker;
  - `include/`: Tgfx, FreeType, glog, and related headers;
  - on Linux, `X11/`, `GL/`, `EGL/`, `GLES2/`, `GLES3/`, and `KHR/`
    development headers plus `libX11`, `libXext`, `libEGL`, `libGLESv2`,
    `libGL`, and `libcrypto` shared libraries, so a clean consumer does not
    need the matching `-dev` packages.
- `thirdparty/_install-windows/` is the Windows MinGW OpenGL payload. CD's
  Windows build-matrix leg builds it with the mcpp MinGW GCC 16.2 toolchain and
  the same install layout (`lib/`, `include/`, `lume_backend.txt`). It is a
  MinGW/WGL build and does not contain X11/EGL/GLES development files.

`package-release.sh` copies `thirdparty/_install` and also copies
`thirdparty/_install-windows` when that directory exists. It validates
`thirdparty/_install/lib/tgfx.a`, `taitank-src/taitank.h`, and (on a Linux host)
`thirdparty/_install/lib/libX11.so`; when the Windows tree is present, it also
validates `thirdparty/_install-windows/lib/tgfx.a`. The script accepts `PYTHON`
(default `python3`) for reading `mcpp.toml`. CD's release job downloads the
Windows payload artifact before packaging; `package-matrix-release.sh` also packages the Vulkan/D3D12 payloads, so the published default archive
contains both trees.

The archive is still a source archive. The eight native dependency submodules
(`tgfx`, `taitank`, `freetype`, `pathkit`, `skcms`, `concurrentqueue`,
`highway`, `glog`) do not travel as submodule sources, so rebuilding
the native stack from scratch still needs a git checkout with submodules. The
archive carries enough to build Lume against the embedded Linux and Windows
OpenGL payloads; it does not carry macOS native libraries. The Windows payload
is MinGW/OpenGL. The default archive embeds OpenGL only; variant archives embed the matching `windows-x64-vulkan` or `windows-x64-d3d12` payload.

### The build program

`build.mcpp` is a build program that mcpp compiles and runs before the module
build. It contributes the native include paths, defines, link inputs, and
platform sources:

- It resolves the thirdparty root from `LUME_THIRDPARTY_DIR`, else `../` when
  Lume sits at `<project>/thirdparty/Lume` and that parent contains
  `tgfx/include`, else `<package>/thirdparty`.
- It imports `mcpplibs.os` for the compile-time target platform constants and
  `LUME_*` environment overrides. On Windows, the build-program link gets the
  openkal-windows link libraries and `-Wl,--allow-multiple-definition` from the
  build-only `tools/mcpp-os-link` dependency; [architecture.md](architecture.md)
  records the mcpp 2026.12.18.1 `cfg(env = "msvc")` workaround.
- It resolves the native install prefix in this order: `LUME_INSTALL_DIR` when
  set; otherwise, on Windows, `<thirdparty>/_install-windows` when that
  directory exists; otherwise `<thirdparty>/_install`. If `<install>/lib` is
missing, `build.mcpp` exits nonzero with an error naming the missing tree and
the `scripts/build-thirdparty.sh`, `LUME_INSTALL_DIR`, and `LUME_THIRDPARTY_DIR`
remedies.
  An explicit `LUME_INSTALL_DIR` overrides the Windows `_install-windows`
  selection.
- It adds `<install>/include`, `<package>/platform`, and the Taitank source
  directory as include directories. It reads `<install>/lume_backend.txt` from
  the selected tree and defines the matching `LUME_BACKEND_*` and `TGFX_USE_*`
  macros; an absent or empty marker means OpenGL, while an unknown non-empty
  marker is a build error naming the allowed values (opengl, vulkan, d3d12,
  metal).
- Taitank is compiled directly into the library: it uses
  `<thirdparty>/taitank/src` when present, else `<package>/taitank-src`.
- It links `tgfx.a`, `liblume_pathkit.a`, `liblume_skcms.a`, `liblume_hwy.a`,
  `libfreetype.a`, and `libglog.a`. For
  every backend other than OpenGL it also links the SPIRV-Cross archives and
  `libshaderc_combined.a`.
- It compiles exactly one window adapter: `platform/win32.cpp` on Windows,
  `platform/linux.cpp` on Linux, `platform/macos_bridge.cpp` with
  `platform/macos.mm` on macOS, and `platform/stub.cpp` elsewhere.
- It appends the platform link libraries (Win32, X11/EGL/GLESv2, or the macOS
  frameworks) and, on MinGW, the `-Wl,--allow-multiple-definition` workaround
  that `build.mcpp` documents.

## Release pipeline

`.github/workflows/cd.yml` runs on a `v*` tag push or on manual dispatch with a
release tag. It has three jobs: `preflight`, `build`, and `release`.

### Version consistency

`scripts/check-version.sh` is the metadata gate. It verifies that the same
version appears in:

1. `mcpp.toml` `[package].version`;
2. `src/config/config.cppm` `kLumeVersion`;
3. `docs/release-notes/v<version>.md`, including the heading `# Lume v<version>`;
4. the top section of `CHANGELOG.md`;
5. the README current-release link (`current release is [v<version>](...)`).

CD passes the resolved tag to the script, so a tag that disagrees with the
manifest fails before any artifact is built or published.

### Preflight

The `preflight` job runs the tag metadata and quality gates on Linux, using the
same contributor scripts as CI:

- `scripts/check-version.sh <version>`;
- `scripts/check.sh --tidy` (ASCII, formatting, glog header, and
  clang-tidy in a bounded worker pool);
- uploads the per-TU tidy logs when present.

### Build matrix and backend payloads

The `build` job needs preflight and calls the reusable
`.github/workflows/build.yml` matrix with the release tag. The Linux and Windows
OpenGL legs obtain native thirdparty (normally from the `native-rolling`
prerelease when its payload key, SHA-256, layout, and marker verify; otherwise
the Actions cache, then a source build), build Lume, run the tests and release
benchmarks; Linux also runs `scripts/check-package.sh`. They upload
`lume-linux-payload` and `lume-windows-payload`. A failure on either platform
stops the release.

The `payloads` job needs preflight and calls
`.github/workflows/backend-payloads.yml`, which builds the Windows Vulkan and
D3D12 native stacks in isolated build/install trees and uploads
`lume-payload-windows-x64-vulkan` and `lume-payload-windows-x64-d3d12`. A failed
backend leg stops publication. Linux Vulkan (no X11 surface in the pinned Tgfx
revision) and macOS (experimental, not built in CI) are excluded and recorded in
`release-matrix.json`.

### Release job

The `release` job needs `preflight`, `build`, and `payloads`:

1. Checks the version again and requires `docs/release-notes/v<tag>.md`. A
   missing or empty file fails the job; there is no CHANGELOG fallback.
2. Downloads the four payload artifacts into `thirdparty/_install`,
   `_install-windows`, `_install-vulkan`, and `_install-d3d12`.
3. Runs `scripts/package-matrix-release.sh`, which builds from one
   `scripts/make-source-archive.sh` source archive:
   - the default combined OpenGL archive
     `weiwei201906.lume-<version>.tar.gz` (Linux GL `_install` + Windows GL
     `_install-windows`);
   - `weiwei201906.lume-<version>-linux-x64-gl.tar.gz`,
     `...-windows-x64-gl.tar.gz`, `...-windows-x64-vulkan.tar.gz`, and
     `...-windows-x64-d3d12.tar.gz`, each with exactly one matching
     `thirdparty/_install` payload and backend marker;
   - the Form A descriptor `weiwei201906.lume.lua` for the default archive,
     `release-matrix.json` (version, commit, per-variant archive/SHA-256,
     platform, backend, marker, exclusions), and `SHA256SUMS` covering every
     archive, descriptor, and manifest.
4. Validates every archive exists, every backend marker matches, and the
   descriptor parses with `mcpp xpkg parse --all-os`.
5. Uploads all archives, descriptor, manifest, and `SHA256SUMS` as a workflow
   artifact.
6. Creates or updates the GitHub release using the release-notes file as the
   body and uploads every asset.

Variant archives are selected by platform/backend; users extract the archive and
set `LUME_INSTALL_DIR=<extracted>/thirdparty/_install` when building from a
separate checkout. The default archive is namespaced and remains the
mcpp-index package:

```text
https://github.com/weiwei201906/Lume/releases/download/v<version>/weiwei201906.lume-<version>.tar.gz
https://github.com/weiwei201906/Lume/releases/download/v<version>/weiwei201906.lume-<version>-windows-x64-vulkan.tar.gz
```

The descriptor uses `namespace = "weiwei201906"`, `name = "lume"`, the package
repository, the GPL-3.0-or-later license, an autoupdate pattern for
`v${version}`, and Linux, macOS, and Windows entries that reference the default
source archive and SHA-256 digest. The default archive and descriptor stay
mcpp-index-compatible; backend variants are additional release assets.
Index publication is an external step; local and git dependency forms work
before the index carries the version.

CD does not extract and rebuild each released variant in a clean consumer; the
Linux package check runs against the built tree, and the post-merge
`sandbox-consistency` job exercises the published default package in an isolated
mcpp home. The Windows build leg executes the Windows consumer path in its
tests/benchmarks, and `backend-payloads.yml` proves each backend native stack
links and produces the expected marker.

## The package consumer check

`scripts/check-package.sh` reproduces the in-repository parts of `mcpp-index`
CI. It requires:

- a clean working tree (`git status --porcelain` must be empty);
- Python 3.11+ with `tomllib` (set `PYTHON` to override), and `mcpp`;
- a native install tree with `tgfx.a` under `LUME_INSTALL_DIR` (default
  `thirdparty/_install`), plus `LUME_THIRDPARTY_DIR` when the thirdparty root is
  not `<repo>/thirdparty`.

It fails closed:

1. Removes stale `*lume-<version>.tar.gz` files and `target/dist/SHA256SUMS`.
2. Runs `scripts/make-source-archive.sh`; a nonzero exit fails the check.
3. Requires exactly one fresh `*lume-<version>.tar.gz` and a non-empty archive.
4. Generates the Form A descriptor with `scripts/emit-xpkg.py` and validates it
   with `mcpp xpkg parse --all-os`; the descriptor must reference the version
   and the archive asset.
5. Computes the archive SHA-256 independently with `sha256sum` (or a Python
   fallback that does not call the generator), writes `target/dist/SHA256SUMS`,
   verifies that file, and checks that the digest in the descriptor is exactly
   one value matching the archive.
6. Creates a temporary headless consumer under `${TMPDIR:-target}` with
   `[dependencies] weiwei201906.lume = { path = "<repo>" }`, imports `lume` and
   `lume.widget.defaults`, and runs `mcpp build && mcpp run`. The consumer builds
   a `Column`/`Text`/`Widget` tree and checks sizing, padding, layout bounds,
   and containment.

The consumer is deliberately headless: it does not start the native window,
render thread, or GPU device. It checks the published module surface, a concrete
widget module, basic setters, layout, and bounds.

## Building from the release archive

The release archive is the source tree plus the embedded Linux and Windows
OpenGL payloads. On Linux, the extracted archive contains `thirdparty/_install`
and `thirdparty/taitank/src`, which are the default paths `build.mcpp` resolves,
so no override is needed:

```bash
tar -xzf weiwei201906.lume-0.1.8.tar.gz
cd lume-0.1.8
mcpp build
mcpp test
```

On Windows, the extracted archive also contains `thirdparty/_install-windows`.
With `LUME_INSTALL_DIR` unset, `build.mcpp` selects that tree on Windows, so a
clean Windows consumer of the release archive needs no install-tree override
either; the same `mcpp build`/`mcpp test` commands apply.

The default archive's embedded payloads are OpenGL only; variant archives carry one matching backend payload (Windows GL/Vulkan/D3D12 or Linux GL). None is a macOS tree. macOS
consumers must point `LUME_INSTALL_DIR` (and `LUME_THIRDPARTY_DIR` when the
thirdparty root differs) at a native macOS install tree. Without one,
`build.mcpp` exits with an actionable missing-tree error. Do not reuse the Linux
or Windows payload on macOS.

To build the archive's source against a normal checkout's native tree instead,
set `LUME_INSTALL_DIR` (it overrides the automatic tree selection on every
platform):

```bash
export LUME_THIRDPARTY_DIR=/path/to/Lume/thirdparty
export LUME_INSTALL_DIR=/path/to/Lume/thirdparty/_install
mcpp build
mcpp test
```

`scripts/make-source-archive.sh` produces the base source archive before the
payloads are added. Use `scripts/package-release.sh` (as CD does) for the
release asset, or set `LUME_THIRDPARTY_DIR`/`LUME_INSTALL_DIR` when testing the
base archive.

## Using Lume from a downstream mcpp project

The dependency key is the package identity `weiwei201906.lume`.

### From a package index

Once the descriptor is published to `mcpp-index`, the dependency can be added
with an exact version:

```bash
mcpp add weiwei201906.lume@0.1.8
```

The descriptor for this checkout is generated into
`target/dist/weiwei201906.lume.lua`; index publication is an external release
step. Before the index carries the version, use one of the manifest forms below.

### Local path

```toml
[dependencies]
weiwei201906.lume = { path = "../Lume" }
```

`scripts/check-package.sh` exercises this form in a scratch consumer.

### Git URL

```toml
[dependencies]
weiwei201906.lume = { git = "https://github.com/weiwei201906/Lume.git", tag = "v0.1.8" }
```

### Native dependencies of a source dependency

A `path` or `git` dependency is a source build of Lume in the consumer's build.
The thirdparty root comes from `LUME_THIRDPARTY_DIR`, else `../` when the
package sits at `<project>/thirdparty/Lume`, else `<dependency>/thirdparty`; the
install tree comes from `LUME_INSTALL_DIR` when set; otherwise, on Windows,
`<thirdparty>/_install-windows` when it exists; otherwise `<thirdparty>/_install`.

- On Linux, the release archive embeds `_install` (OpenGL), so a consumer of
  the archive needs no extra variables.
- On Windows, the release archive embeds `_install-windows` (MinGW OpenGL) and
  `build.mcpp` selects it automatically; a clean Windows consumer needs no
  `LUME_INSTALL_DIR`. A native Windows source checkout built with
  `scripts/build-thirdparty.sh` has its tree in `thirdparty/_install`, which is
  the fallback when `_install-windows` is absent.
- On macOS, a source dependency still needs a native install tree for that
  platform. Set `LUME_THIRDPARTY_DIR` and `LUME_INSTALL_DIR` in the consumer's
  environment; macOS has no embedded payload.
- The backend is read from `<selected install>/lume_backend.txt`, not from a
  `LUME_BACKEND` variable on the consumer. Select the backend by naming the
  install tree configured for it.

Without an install tree, `build.mcpp` exits nonzero with an actionable
missing-tree error before compilation.

## Backend builds

The backend is chosen when the native thirdparty stack is configured, not when
the package is consumed. Tgfx bakes one backend into `tgfx.a` and Lume's
`build.mcpp` reads it back from `<install>/lume_backend.txt`.

| Platform | `LUME_BACKEND` | Status |
| --- | --- | --- |
| Linux | `opengl` | Default; EGL/X11; CI-tested; shipped in the release archive |
| Windows | `opengl` | Default; WGL; CI-tested with MinGW; shipped in the release archive |
| Windows | `vulkan` | Builds and runs with the pinned payloads; local runs only |
| Windows | `d3d12` | Builds and runs with the pinned payloads; local runs only |
| Linux | `vulkan` | Refused at configure: no X11 `VulkanWindow` in this Tgfx revision |
| macOS | `opengl` | CGL; experimental adapter shell; not built in CI |
| macOS | `metal` | Explicit opt-in; needs the shader payload; not built in CI |

`thirdparty/CMakeLists.txt` accepts `auto`, `opengl`, `vulkan`, `d3d12`, and
`metal`; `auto` resolves to `opengl` on every platform. It refuses `vulkan` on
non-Apple Unix, refuses `d3d12` outside Windows, and refuses `metal` outside
Apple. See [backends.md](backends.md) for the CI split and the macOS status.

The release archive ships only the two OpenGL trees (`_install` for Linux and
`_install-windows` for Windows MinGW). Vulkan, D3D12, and Metal are source-build
choices and need a matching install tree selected with `LUME_INSTALL_DIR`.

### Variables

- `LUME_BACKEND` is read by `scripts/build-thirdparty.sh` and
  `thirdparty/CMakeLists.txt`. The resolved value is written to
  `<install>/lume_backend.txt`; `build.mcpp` reads that file, not the variable.
- `LUME_PYTHON` is read by `scripts/build-thirdparty.sh` and passed to CMake for
  shaderc's build-version generation. Without it the script uses `python3` or
  `python` on `PATH`.
- `LUME_BUILD_DIR` is the CMake build tree (default `thirdparty/_build`).
- `LUME_INSTALL_DIR` is the native install prefix (default `thirdparty/_install`)
  and is also read by `build.mcpp` and `check-package.sh`. When set, it
  overrides `build.mcpp`'s automatic Windows selection of
  `thirdparty/_install-windows`.
- `LUME_THIRDPARTY_DIR` selects the thirdparty root for `build.mcpp`.
- `PYTHON` is read by `scripts/check-package.sh` and
  `scripts/package-release.sh` (default `python3`) for `tomllib` and related
  helper work; `LUME_PYTHON` is the separate native-build Python variable.
- `LUME_FORCE_DEPS=1` replaces existing payload checkouts in
  `scripts/fetch-backend-deps.sh`.
- `LUME_BUILD_JOBS` sets the native build's `--parallel` value (default 2).
- `LUME_LINUX_INCLUDE` and `LUME_LINUX_LIBDIR` override the Linux host
  include/lib directories that `build.mcpp` adds for X11 and EGL.

### Pinned dependency payloads

`scripts/fetch-backend-deps.sh <backend>` fetches the payloads Tgfx expects
inside its own worktree, under `thirdparty/tgfx/third_party`:

- SPIRV-Cross and shaderc for every shader-translating backend;
- Vulkan-Headers, volk, and VulkanMemoryAllocator for `vulkan`;
- glslang, SPIRV-Tools, and SPIRV-Headers for shaderc itself.

Each commit is pinned to `thirdparty/tgfx/DEPS` in this checkout; shaderc's own
dependencies follow shaderc's `DEPS` file. `opengl` and `auto` need no payload.
Existing checkouts are reused unless `LUME_FORCE_DEPS=1` is set.
`scripts/build-thirdparty.sh` calls the script automatically for every backend
other than `opengl`/`auto`.

### Commands

OpenGL (default) on Linux or Windows/MinGW:

```bash
./scripts/bootstrap.sh
./scripts/build-thirdparty.sh
./scripts/build.sh
./scripts/test.sh
```

Windows Vulkan:

```bash
LUME_BACKEND=vulkan LUME_PYTHON=/path/to/python.exe \
  LUME_BUILD_DIR=thirdparty/_build-vulkan \
  LUME_INSTALL_DIR=thirdparty/_install-vulkan \
  ./scripts/build-thirdparty.sh
LUME_INSTALL_DIR=thirdparty/_install-vulkan ./scripts/build.sh
LUME_INSTALL_DIR=thirdparty/_install-vulkan ./scripts/check-package.sh
```

Windows D3D12 uses the same sequence with `LUME_BACKEND=d3d12`,
`thirdparty/_build-d3d12`, and `thirdparty/_install-d3d12`. D3D12 also needs
the `dcomp` and `d3dcompiler` import libraries: `scripts/build-thirdparty.sh`
locates `libdcomp.a` for MinGW, and `build.mcpp` links `d3d12`, `dcomp`, and
`d3dcompiler` when the recorded backend is D3D12.

macOS is not built in CI. The adapter shell exists, but treat macOS commands as
intended configuration rather than a verified run:

```bash
# CGL/OpenGL: LUME_BACKEND=auto resolves to opengl
./scripts/build-thirdparty.sh
./scripts/build.sh
```

## Current limitations

- **macOS consumers need their own native tree.** The release archive embeds
  the Linux (`thirdparty/_install`) and Windows MinGW
  (`thirdparty/_install-windows`) OpenGL payloads; it does not embed macOS
  native libraries. Windows consumers of the v0.1.8 archive no longer need
  `LUME_INSTALL_DIR`; macOS consumers still do.
- **The default embedded payloads are OpenGL only; variant archives cover Windows Vulkan/D3D12.** Linux uses EGL/X11 and Windows
  uses MinGW/WGL. Vulkan, D3D12, and Metal are not part of the release archive;
  consumers select them by naming a matching source-built install tree.
- **Older release archives are Linux-only.** The v0.1.5 and v0.1.6 archives
  carried only the Linux payload; Windows consumers of those versions must
  supply a Windows native tree. v0.1.8 and later carry both payloads.
- **macOS is experimental and not built in CI.** The pinned Tgfx revision trips
  Apple Clang's `-Werror` on FreeType pointer signedness, and the adapter shell
  in `platform/macos.mm` has not been exercised on a real macOS host.
- **Linux Vulkan has no X11 surface.** Tgfx's `VulkanWindow` has Win32,
  Android, and OHOS constructors but no X11 surface constructor, and
  `thirdparty/CMakeLists.txt` refuses `LUME_BACKEND=vulkan` on non-Apple Unix.
- **A source build from scratch needs the native dependencies.** The archive
  carries the Linux `_install` and Windows `_install-windows` payloads plus
  Taitank sources, but not the other submodule sources; building the native
  stack needs a git checkout with submodules. Shader payloads are fetched by the
  pinned script and need network access the first time.
- **No prebuilt binary release.** Every consumer compiles Lume from source. The
  release asset is a source archive; there is no prebuilt library distribution.
- **CI does not cover the full backend matrix.** Linux and Windows/MinGW cover
  OpenGL; the Windows release payload is built by CD's `Windows build-matrix leg` job;
  Vulkan and D3D12 were verified by local runs. macOS is not built.
- **The archive is not a minimal consumer distribution.** It is the repository
  at `HEAD` (minus submodule contents) plus the embedded payloads, so it
  includes `docs/`, `scripts/`, `tests/`, and `.github/` as well as the build
  inputs.
- **The repacked archive is not rebuilt by CD.** Release automation checks that
  the repacked archive exists and records its SHA-256; it does not extract and
  build it in a fresh job. The v0.1.8 release notes record a clean Windows
  consumer build of the archive.

## Release checklist for v0.1.8

1. Confirm the version is `0.1.8` in `mcpp.toml`, `kLumeVersion`,
   `docs/release-notes/v0.1.8.md`, `CHANGELOG.md`, and the README current-release
   link; run `./scripts/check-version.sh`.
2. Write or update `docs/release-notes/v0.1.8.md`; CD requires it and uses it as
   the GitHub release body.
3. Commit everything and confirm `git status --porcelain` is empty.
4. Run the local gates on a clean tree: `./scripts/build.sh`, `./scripts/test.sh`,
   `./scripts/tidy.sh`, `./scripts/format.sh --check`, `./scripts/check-ascii.sh`,
   `./scripts/bench.sh`, and `./scripts/check-package.sh`.
5. Tag and push the release: `git tag -a v0.1.8 -m "v0.1.8"` and
   `git push --tags` (or run the CD workflow by hand with tag `v0.1.8`).
6. Let CD preflight, `Windows build-matrix leg`, and release pass, then confirm the
   release job created the GitHub release with the notes and the three
   namespaced assets: `weiwei201906.lume-0.1.8.tar.gz`,
   `weiwei201906.lume.lua`, and `SHA256SUMS`. Confirm the archive contains
   `thirdparty/_install` and `thirdparty/_install-windows`.
7. Open a pull request to `mcpp-index` adding
   `pkgs/w/weiwei201906.lume.lua` with the generated descriptor.

## Verification scope

This page describes the v0.1.8 packaging pipeline from the scripts, workflows,
and build program in this checkout. It does not report a new local release run;
the [v0.1.8 release notes](release-notes/v0.1.8.md) record the iteration's
build, test, benchmark, and package-check results and a clean Windows consumer
build of the archive. CI definitions run `check-package.sh` on Linux and the
Windows/MinGW OpenGL build; the CD `Windows build-matrix leg` job builds the Windows
payload. macOS builds/consumers, index publication, and the public GitHub git
URL are not verified here.




