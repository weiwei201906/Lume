# Packaging

Lume is published as one mcpp package, **`weiwei201906.lume` version `0.2.1`**, and every release
asset is a **source archive with an embedded native payload**. Pick an archive under
[Release assets](#release-assets) and follow
[Building from a release archive](#building-from-a-release-archive); backend support is documented
in [backends.md](backends.md).

Building or packaging needs mcpp **2026.12.18.1** (the CI pin; `mcpplibs.os` 0.4.14 requires mcpp >=
2026.12.13.1), GCC 16.2, CMake 3.20+, Bash, and Python 3.11+ with `tomllib` for the packaging
scripts. `build.mcpp` imports `mcpplibs.os` **0.4.14**; the build-only `lume-mcpp-os-link` package in
`tools/mcpp-os-link` supplies Windows link flags that work around mcpp's `cfg(env = "msvc")` bug, as
recorded in [architecture.md](architecture.md).

## Package identity and contents

| Manifest entry | Value |
| --- | --- |
| Package identity | `weiwei201906.lume` |
| `[package] name` / `namespace` | `lume` / `weiwei201906` |
| `[package] version` | `0.2.1` |
| `[package] standard` / `license` | `c++23` / `GPL-3.0-or-later` |
| `[package] repo` | `https://github.com/weiwei201906/Lume` |
| `[lib] path` | `src/lume.cppm` |
| `[targets.lume]` | `kind = "lib"` |
| `[dependencies]` | `mcpplibs.cmdline = "0.7.0"` |
| `[build-dependencies]` | `mcpplibs.os = "0.4.14"`, `lume-mcpp-os-link` (`tools/mcpp-os-link`) |
| `[build]` | `include_dirs = ["src"]`; `cxxflags = -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion` |

Lume is **library-only**: `mcpp.toml` declares no program target, and **no prebuilt binary release**
is published. A consumer declares `weiwei201906.lume`, and mcpp compiles Lume from the source
archive.

### Modules and compatibility contract

`mcpp.toml` does not list modules: `[lib] path` names the interface root and mcpp derives the module
set, currently **26 modules**. The root `lume` **re-exports twelve modules**: `lume.core`,
`lume.config`, `lume.foundation`, `lume.render`, `lume.layout`, `lume.text`, `lume.widget.defaults`,
`lume.animation`, `lume.gesture`, `lume.engine`, `lume.embedder`, and `lume.app`.
`lume.widget.defaults` re-exports the concrete widget modules and provides
`RegisterDefaultWidgets()`. Other modules are importable, but
**only the re-exported surface is the compatibility contract**; see [widgets.md](widgets.md) for the
widget API.

## Release assets

Each release publishes **eight assets** from `target/dist/` and attaches all eight to the GitHub
release:

| Asset | Contents |
| --- | --- |
| `weiwei201906.lume-0.2.1.tar.gz` | **Default** archive: source plus Linux GL `_install` and Windows GL `_install-windows` |
| `weiwei201906.lume-0.2.1-linux-x64-gl.tar.gz` | One matching `thirdparty/_install` (Linux x64, OpenGL/EGL) |
| `weiwei201906.lume-0.2.1-windows-x64-gl.tar.gz` | One matching `thirdparty/_install` (Windows x64, WGL) |
| `weiwei201906.lume-0.2.1-windows-x64-vulkan.tar.gz` | One matching `thirdparty/_install` (Windows x64, Vulkan) |
| `weiwei201906.lume-0.2.1-windows-x64-d3d12.tar.gz` | One matching `thirdparty/_install` (Windows x64, D3D12) |
| `weiwei201906.lume.lua` | Form A descriptor for the default archive |
| `release-matrix.json` | Machine-readable release matrix |
| `SHA256SUMS` | SHA-256 for the five archives, the descriptor, and the matrix |

The default archive is **the mcpp-index package**; variant archives are additional release assets.
It keeps the backward-compatible layout (Linux GL in `thirdparty/_install`, Windows GL in
`thirdparty/_install-windows`). Each variant is `weiwei201906.lume-<version>-<variant>.tar.gz` and
carries **exactly one** native tree at `thirdparty/_install`: Linux GL, Windows GL, Windows Vulkan,
or Windows D3D12.

`release-matrix.json` is schema 1 and records the package, version, commit, default archive
name/SHA-256, descriptor name/SHA-256, `default_payloads` (`platform`, `backend`, `layout`,
`marker`), `variants` (`variant`, `platform`, `arch`, `backend`, `archive`, `payload_layout`,
`payload_marker`, `sha256`), and `exclusions`. `SHA256SUMS` covers the
**five archives, the descriptor, and the matrix manifest**.

The Form A descriptor sets `namespace = "weiwei201906"`, `name = "lume"`, the repository,
the GPL-3.0-or-later license, a `v${version}` autoupdate pattern, and Linux, macOS, and
Windows entries that reference the default archive and its SHA-256.

### Archive layout

Every archive extracts under the top-level directory `weiwei201906.lume-<version>/` (here
`weiwei201906.lume-0.2.1/`). The default archive holds:

```text
weiwei201906.lume-0.2.1/
  .clang-format, .clang-tidy, .gitattributes, .gitignore, .gitmodules
  .github/ (workflows, templates)
  CHANGELOG.md, LICENSE, README.md
  build.mcpp, mcpp.toml
  docs/, scripts/, src/, tests/, platform/, tools/mcpp-os-link/
  thirdparty/
    CMakeLists.txt, shims/, stubs/
    taitank/                 full Taitank subtree (without .git)
    _install/                Linux OpenGL/EGL native payload
    _install-windows/        Windows MinGW OpenGL/WGL native payload
  taitank-src/               copy of thirdparty/taitank/src
```

A variant archive has the same source tree with **only** `thirdparty/_install/` (no
`_install-windows`), and its `lume_backend.txt` matches the variant's backend. Of the native
dependencies, only Taitank travels as source: `thirdparty/taitank/` is the full subtree without
`.git`, and `taitank-src/` mirrors `thirdparty/taitank/src`. The remaining submodules do not travel
as source; rebuilding the native stack from scratch needs a git checkout with submodules and the
pinned Tgfx-DEPS payloads: FreeType for every backend, plus the shader payloads for non-OpenGL
backends (see [backends.md](backends.md)). FreeType is fetched into
`thirdparty/tgfx/third_party/freetype` at the commit `thirdparty/tgfx/DEPS` pins (2.14.3,
`0a0221a1`); there is no separate `thirdparty/freetype` submodule.

Each payload contains `lib/`, `include/`, and `lume_backend.txt`. `lib/` carries `tgfx.a`,
`liblume_pathkit.a`, `liblume_skcms.a`, `liblume_hwy.a`, `libfreetype.a` (built from Tgfx's pinned
FreeType 2.14.3), and `libglog.a`;
non-OpenGL payloads also carry `libshaderc_combined.a` and the SPIRV-Cross archives. The Linux tree
is augmented at packaging time with `X11/`, `GL/`, `EGL/`, `GLES2/`, `GLES3/`, and `KHR/` headers
plus `libX11`, `libXext`, `libEGL`, `libGLESv2`, `libGL`, and `libcrypto` shared libraries, so a
clean Linux consumer needs **no matching `-dev` packages**. The Windows tree is a **MinGW/WGL**
payload and has no X11/EGL/GLES development files.

### Build program contract

`build.mcpp` runs before the module build and contributes native include paths, defines, link
inputs, and the platform adapter. These resolution rules are the contract for archives and for
`path`/`git` dependencies:

- **Thirdparty root:** `LUME_THIRDPARTY_DIR`, else `../` when Lume sits at
  `<project>/thirdparty/Lume` and that parent contains `tgfx/include`, else `<package>/thirdparty`.
- **Install tree:** `LUME_INSTALL_DIR` when set; otherwise, on Windows,
  `<thirdparty>/_install-windows` when that directory exists; otherwise `<thirdparty>/_install`. An
  explicit `LUME_INSTALL_DIR` overrides the Windows auto-selection.
- **Missing tree:** if `<install>/lib` is missing, the build exits nonzero before compilation with
  an error naming the missing tree and the `scripts/build-thirdparty.sh`, `LUME_INSTALL_DIR`, and
  `LUME_THIRDPARTY_DIR` remedies.
- **Backend:** read from `<install>/lume_backend.txt`, **not** from `LUME_BACKEND`. The keyed marker
  is two lines, `platform=<os>` and `backend=<backend>`; the platform must equal the build target,
  and the backend must have a bridge for that platform. An absent or empty marker means OpenGL; a
  legacy single-line backend name is accepted; an unknown value, missing/duplicate key, or
  platform/backend mismatch is a build error naming the offending marker. The marker defines
  `LUME_BACKEND_*` and `TGFX_USE_*` and selects only that backend's link libraries; see
  [backends.md](backends.md). The standalone `scripts/check-backend-marker.sh` check accepts an
  install directory or marker file plus the platform and backend.
- **Taitank:** compiled into the library from `<thirdparty>/taitank/src` when present, else
  `<package>/taitank-src`.
- **Adapter:** exactly one of `platform/win32.cpp`, `platform/linux.cpp`,
  `platform/macos_bridge.cpp` plus `platform/macos.mm`, or `platform/stub.cpp`.
- **Link inputs:** `tgfx.a` followed by the vendor archives; SPIRV-Cross and `libshaderc_combined.a`
  for every non-OpenGL backend; platform libraries (Win32/D3D, X11/EGL/GLESv2, or macOS frameworks);
  and on MinGW `-Wl,--allow-multiple-definition`.

## Release pipeline

[.github/workflows/cd.yml](https://github.com/weiwei201906/Lume/blob/main/.github/workflows/cd.yml) runs on a **`v*` tag push** or
**manual dispatch with a release tag**. `release` needs every upstream job, so
**a failed build or payload leg blocks publication**.

| Job | Needs | Output |
| --- | --- | --- |
| `preflight` | - | Validates tag and version metadata, ASCII, format, and clang-tidy; uploads `tidy-logs` |
| `build` | `preflight` | Calls `build.yml` for Linux and Windows OpenGL: build, tests, benchmarks, Linux `check-package.sh`; uploads `lume-linux-payload` and `lume-windows-payload` |
| `payloads` | `preflight` | Calls `backend-payloads.yml` for Windows Vulkan and D3D12 native stacks; uploads `lume-payload-windows-x64-vulkan` and `lume-payload-windows-x64-d3d12` |
| `release` | `preflight`, `build`, `payloads` | Packages, validates, uploads, and publishes the eight assets |

The `release` job downloads the four payloads into `thirdparty/_install`, `_install-windows`,
`_install-vulkan`, and `_install-d3d12`, then runs `scripts/package-matrix-release.sh`. It requires
non-empty `docs/release-notes/v<tag>.md` (there is **no CHANGELOG fallback**) and uses that file as
the GitHub release body. It validates that all five archives exist, that the descriptor parses with
`mcpp xpkg parse --all-os`, and that `sha256sum -c SHA256SUMS` passes. It uploads the
`lume-package-<version>` artifact and creates or updates the release with all eight assets; the
release job also runs `check-version.sh` again against the resolved version.

### Version metadata gate

`scripts/check-version.sh [expected-version]` verifies that the same version appears in all five
places:

1. `mcpp.toml` `[package].version`;
2. `src/config/config.cppm` `kLumeVersion`;
3. `docs/release-notes/v<version>.md`, whose first line is `# Lume v<version>`;
4. the top section of `CHANGELOG.md`, `## [<version>]`;
5. the README current-release link
   `current release is [v<version>](docs/release-notes/v<version>.md)`.

CD passes the resolved tag, so
**a tag that disagrees with the manifest fails before any artifact is built or published**.

### Source and archive construction

`scripts/make-source-archive.sh` is the **sole source-archive producer**: it runs `git archive` on
committed `HEAD` with the `weiwei201906.lume-<version>/` prefix. mcpp 2026.12.18.1's publish
pipeline has a **sha256 hashing bug**, so packaging does not use `mcpp publish`; `scripts/emit-xpkg.py`
generates the descriptor and `mcpp xpkg parse` validates it.

`scripts/package-matrix-release.sh` is CD's only archive producer. It requires a
**clean working tree**, Python 3.11+, and all four payload directories, and validates `VERSION`
(optional; defaults to and must match `mcpp.toml`). It removes stale outputs, builds one base source
archive, replaces the git-archive submodule placeholders with the Taitank subtree and `taitank-src`,
and validates every payload marker and required archive. It then validates each packaged tree: exact
payload counts, Taitank sources, no `thirdparty/taitank/.git`, and the Linux X11 payload on Linux.
It fixes tar metadata to the release commit and uses `gzip -n`, so
**repeated runs on the same commit produce identical archive bytes**. The descriptor digest, matrix,
and `SHA256SUMS` are verified in a staging directory before the complete set is moved to
`target/dist`.

`scripts/package-release.sh` is a **standalone default-archive helper**: it runs
`make-source-archive.sh`, adds `_install` and (when present) `_install-windows`, and writes only
`weiwei201906.lume-<version>.tar.gz`. It does not produce variant archives, `release-matrix.json`,
or `SHA256SUMS`.

### Rolling native payloads

[.github/workflows/payloads.yml](https://github.com/weiwei201906/Lume/blob/main/.github/workflows/payloads.yml) publishes cache-like native
payloads on the **`native-rolling`** prerelease on relevant `main` pushes and manual dispatch. Only
`main` publishes, and only its `publish` job has `contents: write`. The four assets map to the
release variants; the manifest keeps the OpenGL keys `linux` and `windows` unchanged for `build.yml`
compatibility:

| `native-payloads.json` key | Rolling asset | Variant |
| --- | --- | --- |
| `linux` | `native-linux-x64-gl.tar.zst` | `linux-x64-gl` |
| `windows` | `native-windows-x64-gl.tar.zst` | `windows-x64-gl` |
| `windows-vulkan` | `native-windows-x64-vulkan.tar.zst` | `windows-x64-vulkan` |
| `windows-d3d12` | `native-windows-x64-d3d12.tar.zst` | `windows-x64-d3d12` |

The prerelease also carries `native-payloads.json` and `SHA256SUMS` covering the four archives and
the manifest. Each archive extracts to a top-level `_install/`; extract it into a checkout's
`thirdparty/` or point `LUME_INSTALL_DIR` at the extracted `_install`. The manifest records the
source commit, per-leg payload key, compiler, CMake version, file-set hash, submodule commits, and
each asset's SHA-256 and size. Rolling assets are **best effort and cache-like**: a missing, stale,
or rejected asset costs build time, never correctness.

`build.yml` resolves native thirdparty in this order: the rolling asset when its manifest key
matches the key computed from runner OS, backend, compiler/CMake versions, build scripts,
shims/stubs, and pinned submodule commits (**verify SHA-256, `_install` layout, and OpenGL
marker**), then the **Actions cache** keyed by the same key, then `scripts/build-thirdparty.sh`. The
cache is restored only after a rolling miss, is saved only after a successful source build, and is
never populated on a rolling hit.

## Consumer checks

### Package consumer check

`scripts/check-package.sh` (`scripts/check.sh --package`) reproduces the in-repo parts of mcpp-index
CI against the built tree. It requires a **clean working tree**, Python 3.11+ with `tomllib`
(`PYTHON`), `mcpp`, and a native install tree with `tgfx.a` under `LUME_INSTALL_DIR` (default
`thirdparty/_install`); set `LUME_THIRDPARTY_DIR` when the thirdparty root is not
`<repo>/thirdparty`. It **fails closed**:

1. Removes stale `*lume-<version>.tar.gz` files and `target/dist/SHA256SUMS`.
2. Runs `scripts/make-source-archive.sh` and requires exactly one fresh, non-empty
   `*lume-<version>.tar.gz`.
3. Generates a temporary Form A descriptor with `scripts/emit-xpkg.py` and validates it with
   `mcpp xpkg parse --all-os`; the descriptor must reference `releases/download/v<version>/<asset>`.
4. Computes the archive SHA-256 independently with `sha256sum` (or the Python fallback, which never
   calls the generator), writes and verifies `target/dist/SHA256SUMS`, and requires exactly one
   descriptor digest equal to the archive digest.
5. Creates a temporary **headless** consumer under `${TMPDIR:-target}` with
   `weiwei201906.lume = { path = "<repo>" }`, imports `lume` and `lume.widget.defaults`, and runs
   `mcpp build && mcpp run`. It checks fluent `Options`/`Build` factories, a registered `Widget`
   subclass, `Column`/`Text`/`Button`/`TextField`, focus and click dispatch, and layout bounds and
   containment.

The consumer does **not** start a native window, render thread, or GPU device; it validates the
published module surface and headless widget behavior.

### Post-merge sandbox check

`scripts/check-sandbox.sh` is the **post-merge public-package gate** in
[ci.yml](https://github.com/weiwei201906/Lume/blob/main/.github/workflows/ci.yml)'s `sandbox-consistency` job (Linux and Windows). It runs on
pushes to `main`, `v*` tags, and `workflow_dispatch`,
**not on pull requests, the nightly schedule, or CD preflight**, because the public index entry and
release asset must already exist.

The script requires mcpp 2026.12.18.1 (`MCPP_EXPECTED_VERSION` override), verifies local version
metadata, and initializes a fresh isolated `MCPP_HOME`. It asserts through
`mcpp self env --format json` that every path stays inside the sandbox, and checks
`mcpp self doctor` for a consistent, self-contained home. It then inspects the public mcpp-index
descriptor fetched from scratch: if the descriptor is missing or does not list the manifest version,
it prints **`SKIP` and exits 0**; a skipped run is **not a pass**. Otherwise the descriptor must
name the expected release asset URL and SHA-256 for Linux, Windows, and macOS; the Linux archive is
downloaded and its SHA-256 verified. The script installs gcc@16.2.0, runs `mcpp new`, adds
`weiwei201906.lume@<version>` from the public index (no path or git dependency and no index
override), and builds and runs a headless consumer that must print **`lume-sandbox-ok`**. Only then
does it report `PASS`. It never falls back to path or git dependencies or the repository's own
caches. Set `LUME_KEEP_SANDBOX=1` to inspect the sandbox; `PYTHON` selects Python.

## Building from a release archive

Extract the default archive and build: on Linux `thirdparty/_install` is selected automatically, and
on Windows `thirdparty/_install-windows` is selected automatically when `LUME_INSTALL_DIR` is unset.
Neither needs an override or a native build:

```bash
tar -xzf weiwei201906.lume-0.2.1.tar.gz
cd weiwei201906.lume-0.2.1
mcpp build
mcpp test
```

Use the **MSYS2 MINGW64 shell and the mcpp MinGW GCC 16.2 toolchain** on Windows. To build a
**variant**, extract it into a separate directory and use the same commands; its single
`thirdparty/_install` and `lume_backend.txt` select the backend on either platform:

```bash
mkdir -p /tmp/lume-vulkan
tar -xzf weiwei201906.lume-0.2.1-windows-x64-vulkan.tar.gz -C /tmp/lume-vulkan
cd /tmp/lume-vulkan/weiwei201906.lume-0.2.1
mcpp build
mcpp test
```

To build a checkout's source against an extracted tree instead, point `LUME_INSTALL_DIR` at that
tree (it overrides the automatic selection on every platform):

```bash
export LUME_THIRDPARTY_DIR=/path/to/Lume/thirdparty
export LUME_INSTALL_DIR=/path/to/Lume/thirdparty/_install
mcpp build
mcpp test
```

**macOS** has no embedded or published payload. A macOS consumer must supply its own native macOS
install tree and set `LUME_INSTALL_DIR` (and `LUME_THIRDPARTY_DIR` when the thirdparty root differs);
without one, `build.mcpp` exits with the missing-tree error.
**Do not reuse the Linux or Windows payload on macOS.** macOS arm64 OpenGL/CGL is built and tested in
CI (headless tests and benchmarks) but is not a released payload; see [backends.md](backends.md).

The [v0.2.1 release notes](release-notes/v0.2.1.md) record that iteration's build, test, and
packaging evidence.

## Using Lume from a downstream project

Declare the dependency key `weiwei201906.lume`. Once the release descriptor is published to
`mcpp-index`, pin the exact version:

```bash
mcpp add weiwei201906.lume@0.2.1
```

Index publication is an **external release step**; before the index carries the version, use a
manifest form below. `target/dist/weiwei201906.lume.lua` is the Form A descriptor for the default
archive.

### Path and git dependencies

```toml
[dependencies]
weiwei201906.lume = { path = "../Lume" }
```

```toml
[dependencies]
weiwei201906.lume = { git = "https://github.com/weiwei201906/Lume.git", tag = "v0.2.1" }
```

`scripts/check-package.sh` exercises the path form, and `scripts/check-sandbox.sh` exercises the
public index form. A `path` or `git` dependency is a
**source build of Lume in the consumer's build**.

### Native dependencies of a source dependency

The consumer follows [build.mcpp's resolution rules](#build-program-contract): thirdparty root from
`LUME_THIRDPARTY_DIR`, then `../` for `<project>/thirdparty/Lume`, then `<dependency>/thirdparty`;
install tree from `LUME_INSTALL_DIR`, else Windows `_install-windows`, else `_install`. The backend
comes from the selected tree's `lume_backend.txt`, **not** from a `LUME_BACKEND` variable in the
consumer's environment; select the backend by naming a matching install tree. In practice:

- **Linux release archive:** `_install` (OpenGL) is embedded, so no variables are needed.
- **Windows release archive:** the default archive's `_install-windows` (MinGW OpenGL) is selected
  automatically, and a variant archive's single `_install` is selected too. A native Windows
  checkout built with `scripts/build-thirdparty.sh` uses `thirdparty/_install`, the fallback when
  `_install-windows` is absent.
- **macOS:** a source dependency needs a native macOS install tree; set `LUME_INSTALL_DIR` and, if
  needed, `LUME_THIRDPARTY_DIR`. No payload is embedded or published; macOS is CI-tested only.
- **Other backends:** point `LUME_INSTALL_DIR` at a source-built `thirdparty/_install-vulkan` or
  `_install-d3d12`.

Without an install tree, `build.mcpp` exits nonzero with the missing-tree error before compilation.

## Environment variables

| Variable | Used by | Meaning / default |
| --- | --- | --- |
| `LUME_BACKEND` | `build-thirdparty.sh`, CMake | Native backend: `auto` (default, resolves to `opengl`), `opengl`, `vulkan`, `d3d12`, `metal`; written to `lume_backend.txt`; does not configure `build.mcpp` |
| `LUME_PYTHON` | `build-thirdparty.sh` | Python executable for shaderc's build-version generation; falls back to `python3`, then `python` on `PATH` |
| `LUME_BUILD_DIR` | `build-thirdparty.sh` | CMake build tree; default `<thirdparty>/_build` |
| `LUME_INSTALL_DIR` | `build-thirdparty.sh`, `build.mcpp`, `check-package.sh` | Native install prefix; default `<thirdparty>/_install`; overrides Windows `_install-windows` auto-selection in `build.mcpp` |
| `LUME_THIRDPARTY_DIR` | scripts and `build.mcpp` | Thirdparty root; default `<repo>/thirdparty` |
| `LUME_BUILD_JOBS` | `build-thirdparty.sh` | Native build parallelism; default detected CPUs capped at **8**; CI uses 4 |
| `LUME_FORCE_DEPS` | `fetch-backend-deps.sh` | `1` replaces existing payload checkouts |
| `LUME_LINUX_INCLUDE`, `LUME_LINUX_LIBDIR` | `build.mcpp` | Override Linux host include/lib directories added for X11/EGL |
| `PYTHON` | `check-package.sh`, `check-sandbox.sh`, `package-matrix-release.sh`, `package-release.sh`, `make-source-archive.sh` | Python **3.11+** with `tomllib`; default `python3` (some scripts fall back to `python`); distinct from `LUME_PYTHON` |
| `LUME_PAYLOAD_LINUX_GL`, `LUME_PAYLOAD_WINDOWS_GL`, `LUME_PAYLOAD_WINDOWS_VULKAN`, `LUME_PAYLOAD_WINDOWS_D3D12` | `package-matrix-release.sh` | Payload directories; defaults `thirdparty/_install`, `_install-windows`, `_install-vulkan`, `_install-d3d12` |
| `VERSION` | `package-matrix-release.sh` | Optional expected version; must match `mcpp.toml` |

## Limitations

- **No prebuilt binary release.** Every release asset is a source archive; consumers compile Lume.
- **macOS needs its own native tree.** No macOS payload is embedded or published. macOS arm64
  OpenGL/CGL is built and tested in CI, but consumers must build their own native tree and set
  `LUME_INSTALL_DIR`; do not reuse Linux or Windows payloads.
- **Linux Vulkan is unavailable.** The pinned Tgfx revision has no X11 `VulkanWindow`;
  `thirdparty/CMakeLists.txt` refuses `LUME_BACKEND=vulkan` on non-Apple Unix.
- **Windows Vulkan/D3D12 runtime is not CI-tested.** CD builds and verifies their native payloads
  and ships variant archives, but runtime smoke tests are local. OpenGL is the CI-runtime-tested and
  default backend.
- **A native rebuild needs the submodules.** The archive embeds OpenGL payloads plus Taitank
  sources, but not the other submodule sources; rebuilding the native stack needs a git checkout
  with submodules and the network-fetched Tgfx-DEPS payloads on first use (FreeType for every
  backend; shader payloads for non-OpenGL backends).
- **The archive is not a minimal consumer distribution.** It is committed `HEAD` plus payloads and
  Taitank, so it includes `.github/`, `docs/`, `scripts/`, and `tests/`.
- **Release automation does not rebuild every variant in a clean consumer.** It validates archives,
  markers, the descriptor, and checksums. The Linux package check runs against the built tree;
  `sandbox-consistency` exercises the published default package in a fresh mcpp home on Linux and
  Windows. `backend-payloads.yml` builds each Windows Vulkan/D3D12 native stack and verifies its
  marker and required archives.

## Release checklist

1. Set the version in all five metadata places and add `docs/release-notes/v<version>.md`; run
   `./scripts/check-version.sh`.
2. Commit and confirm `git status --porcelain` is empty.
3. On a clean tree run `./scripts/check.sh --fast`, `./scripts/check.sh --tidy`,
   `./scripts/build.sh`, `./scripts/test.sh`, `./scripts/bench.sh`, and `./scripts/check-package.sh`
   (or `./scripts/check.sh --all` for most of these).
4. Tag and push (`git tag -a v<version> -m "v<version>"`, `git push --tags`) or run CD manually with
   the tag.
5. Confirm `preflight`, `build`, `payloads`, and `release` pass; the GitHub release has
   **eight assets**; the default archive has both GL trees and each variant exactly one matching
   `_install`.
6. Open the `mcpp-index` pull request adding `pkgs/w/weiwei201906.lume.lua` from
   `target/dist/weiwei201906.lume.lua`.
7. After the index entry is published, run CI manually (`workflow_dispatch`) or push to `main`/a
   `v*` tag so `sandbox-consistency` reports **PASS**; `SKIP` is not a pass.
