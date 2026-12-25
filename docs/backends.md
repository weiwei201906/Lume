# Graphics backends

Lume selects **one Tgfx backend** when the native thirdparty stack is configured. The platform and
backend are recorded in `lume_backend.txt` in the selected install tree; `build.mcpp` reads that
marker, defines `LUME_BACKEND_*` and `TGFX_USE_*`, and links only that backend's libraries.
Platform adapters expose opaque native surfaces; the `tgfx_bridge_*` translation units own every
Tgfx window type. `LUME_BACKEND` configures only the native stack, **not** the Lume module build.
Start with the [support matrix](#support-matrix) or jump to [Build](#build); see
[packaging.md](packaging.md) for install-tree resolution.

## Support matrix

| Platform | `LUME_BACKEND` | Native surface | Automated coverage | Release asset |
| --- | --- | --- | --- | --- |
| Linux x64 | `opengl` (default) | EGL/OpenGL ES + X11 | CI and CD: build, tests, benchmarks, `check-package.sh`; post-merge sandbox | default archive + `linux-x64-gl` |
| Windows x64 | `opengl` (default) | WGL/OpenGL, MinGW GCC 16.2 | CI and CD: build, tests, benchmarks; CD payload upload; post-merge sandbox | default archive + `windows-x64-gl` |
| Windows x64 | `vulkan` | Vulkan, MinGW GCC 16.2 | CD: native payload build and verification; runtime smoke local | `windows-x64-vulkan` |
| Windows x64 | `d3d12` | D3D12, MinGW GCC 16.2 | CD: native payload build and verification; runtime smoke local | `windows-x64-d3d12` |
| Linux | `vulkan` | Unavailable: no X11 `VulkanWindow` | Refused at configure | Excluded |
| macOS arm64 | `opengl` | CGL/OpenGL | CI: native build, headless tests, benchmarks | None (CI-only, not released) |
| macOS arm64 | `metal` | Explicit opt-in; shader payload required | None (experimental, not CI) | None (experimental) |

`thirdparty/CMakeLists.txt` accepts `auto`, `opengl`, `vulkan`, `d3d12`, and `metal`;
**`auto` resolves to `opengl` on every platform**. It refuses `vulkan` on non-Apple Unix, `d3d12`
outside Windows, and `metal` outside Apple. Linux Vulkan has no X11 `VulkanWindow` surface in the pinned
Tgfx revision, so Linux stays on EGL/OpenGL.

## How the backend is selected

`scripts/build-thirdparty.sh` and `thirdparty/CMakeLists.txt` read `LUME_BACKEND` and write the resolved
value to `<install>/lume_backend.txt` (`LUME_INSTALL_DIR`, default `thirdparty/_install`). The keyed
marker has two lines:

```text
platform=windows
backend=d3d12
```

`build.mcpp` reads that marker, **never `LUME_BACKEND`**. `platform` must equal `mcpp::target_os()`
(`windows`, `linux`, or `macos`), and `backend` must have a bridge for that platform
(`windows=opengl/vulkan/d3d12`, `linux=opengl`, `macos=opengl/metal`). A missing line, unknown key,
duplicate key, mismatched platform, or unsupported pair is a build error naming the offending marker.
An absent or empty marker still means OpenGL; a legacy single-line backend name
(`opengl`, `vulkan`, `d3d12`, or `metal`) is also accepted for old install trees. To build Lume for a
backend, pass the matching install tree with `LUME_INSTALL_DIR`; do not set `LUME_BACKEND` for
`build.sh` or for a consumer. The standalone `scripts/check-backend-marker.sh` check accepts an
install directory or marker file plus the platform and backend, and applies the same checks outside
the build program. See
[packaging.md](packaging.md#build-program-contract).

On MinGW, **non-OpenGL builds force-include `thirdparty/shims/mingw_prelude.h`**. Tgfx assumes Microsoft
SDK include order, while MinGW's `<basetyps.h>` and `<rpc.h>` macros collide with Tgfx identifiers; the
OpenGL MinGW build does not use the prelude. **Link libraries are selected per backend**: only
`opengl` links `opengl32`; only `d3d12` links `d3d12`, `dcomp`, `d3dcompiler`, and `dxgi`; Vulkan
uses volk's dynamic loader and links neither. All Windows backends share the common Win32/Tgfx
import libraries. This keeps a missing `dcomp`/D3D12 archive from being hidden by another backend's
link set.

## Platform and backend bridge

`platform/platform.h` declares a platform-only `PlatformWindow`; its `NativeSurface()` returns
`PlatformNativeSurface{kind, handle}` (`platform/platform_surface.h`) and names no Tgfx type.
`src/embedder/tgfx_bridge.cpp` validates the compiled backend against that surface's
`NativeSurfaceKind` with one fixed compatibility table, then calls the backend translation unit
selected by `build.mcpp` (`tgfx_bridge_<platform>_<backend>.cxx`). Window creation runs inside
`PlatformWindow::RunOnWindowThread`, which macOS needs for AppKit. Unsupported pairs and missing
handles fail closed with a log message before any Tgfx call. The include contract is explicit:
bridge translation units include `tgfx/gpu/Window.h` in the global module fragment before the bridge
headers, and tests can replace the backend factory through the private
`embedder/tgfx_bridge_test_seam.h` without touching the platform fake.

Vulkan, D3D12, and Metal translate GLSL to SPIR-V/HLSL/MSL at runtime and link **shaderc** (with glslang
and SPIRV-Tools), **SPIRV-Cross**, and, for Vulkan, **Vulkan-Headers, volk, and VulkanMemoryAllocator**.
`scripts/fetch-backend-deps.sh <backend>` fetches the pinned checkouts into
`thirdparty/tgfx/third_party/`; commits come from `thirdparty/tgfx/DEPS`, and shaderc's nested
dependencies follow its own `DEPS`. The script also fetches Tgfx's **FreeType** pin (`2.14.3`,
`0a0221a1`) into `thirdparty/tgfx/third_party/freetype` for **every** backend, including `opengl`/`auto`;
Lume has no separate `thirdparty/freetype` submodule. `scripts/build-thirdparty.sh` calls the script
for every backend, and OpenGL/`auto` need no shader payload. Tgfx compiles its FreeType vector backend
from that pinned tree, and FreeType 2.14.3 is warning-clean under Apple Clang `-Werror` (the old
`-Wno-error` workaround for `FTPath.cpp` is gone).

## CI/CD coverage

| Workflow | Trigger | Coverage |
| --- | --- | --- |
| `ci.yml` -> `build.yml` | Non-doc push/PR, nightly, manual | Linux + Windows + macOS arm64 OpenGL: native stack, Lume build, tests, release benchmarks; Linux `check-package.sh` |
| `ci.yml` `sandbox-consistency` | Push to `main`, `v*` tag, manual | Linux + Windows public default package in a fresh mcpp home; `SKIP` until published |
| `cd.yml` `build` -> `build.yml` | CD | Linux + Windows + macOS arm64 OpenGL; Linux/Windows upload `lume-linux-payload` and `lume-windows-payload`, macOS uploads nothing; Linux `check-package.sh` |
| `cd.yml` `payloads` -> `backend-payloads.yml` | CD | Windows Vulkan + D3D12 native stacks; verifies marker and shader archives; uploads `lume-payload-windows-x64-vulkan` and `lume-payload-windows-x64-d3d12` |
| `payloads.yml` | Native-input pushes to `main`, manual | Rolling `native-<variant>.tar.zst` for the four Linux/Windows variants on `native-rolling`; builds payloads only (no macOS asset) |

A failed Linux, Windows, or macOS OpenGL leg **or** a failed Windows Vulkan/D3D12 payload leg
**blocks publication**. CD does not build Lume or run Lume tests for Vulkan/D3D12:
`backend-payloads.yml` builds the native stacks and verifies their installed markers and archives, and
the release packages those trees. PR CI runs the Linux/Windows/macOS OpenGL matrix. macOS has no
rolling payload, so its leg always uses the Actions cache or a source build; its tests are headless
(the fake-window seam), so no display or GPU presentation is required.

## Verified locally vs automated

- **Linux and Windows OpenGL** are the automated runtime paths: CI/CD build the native stack and Lume,
  run tests and benchmarks; Linux runs `check-package.sh`; `sandbox-consistency` consumes the public
  default package on both platforms. These are the **release-verified defaults**.
- **macOS arm64 OpenGL/CGL** is built and exercised by CI (native stack, Lume build, headless tests,
  benchmarks) with Apple Clang; it is a **CI-only gate**, not a released payload. The tests use the
  headless fake-window seam, so real Cocoa window/surface presentation is not exercised in CI.
  The adapter is no longer format-check-only; Metal is still experimental and not built in CI.
- **Windows Vulkan and D3D12** native stacks are built and verified by CD. In the v0.2.1 iteration both
  were built with the pinned payloads and the MinGW toolchain and smoke-tested locally with the library
  and its package consumer; **runtime smoke tests remain local** and are not part of PR CI.
- **macOS** has a CI build/test leg but no payload. `platform/macos.mm` compiles with Apple Clang in
  CI and runs the headless tests; real window/surface presentation and Metal remain **unverified**.

## Build

Prerequisites are mcpp 2026.12.18.1, GCC 16.2 (MinGW GCC 16.2 on Windows), CMake 3.20+, and Bash
(MSYS2 MINGW64 or Git Bash on Windows). On macOS, use an Apple Silicon host with CMake and the Xcode
Command Line Tools; mcpp's macOS wheel is arm64-only. Build the native stack, then Lume against the
same install tree; keep non-default trees separate so a marker can never be confused with OpenGL.

OpenGL (default) on Linux or Windows/MinGW:

```bash
./scripts/bootstrap.sh
./scripts/build-thirdparty.sh
./scripts/build.sh
./scripts/test.sh
```

Windows Vulkan:

```bash
LUME_BACKEND=vulkan \
LUME_PYTHON=/path/to/python.exe \
LUME_BUILD_DIR=thirdparty/_build-vulkan \
LUME_INSTALL_DIR=thirdparty/_install-vulkan \
./scripts/build-thirdparty.sh
LUME_INSTALL_DIR=thirdparty/_install-vulkan ./scripts/build.sh
LUME_INSTALL_DIR=thirdparty/_install-vulkan ./scripts/test.sh
LUME_INSTALL_DIR=thirdparty/_install-vulkan ./scripts/check-package.sh
```

D3D12 uses the same sequence with `LUME_BACKEND=d3d12`, `thirdparty/_build-d3d12`, and `thirdparty/_install-d3d12`.

`LUME_PYTHON` points CMake at Python for shaderc's build-version generation;
**set it explicitly on Windows for non-OpenGL backends**. On Linux/macOS, `python3` or `python` on `PATH` is found
automatically. `LUME_BUILD_JOBS` sets native build parallelism (**default: detected CPUs capped at 8**).
`scripts/check-package.sh` forwards `LUME_INSTALL_DIR`/`LUME_THIRDPARTY_DIR` to its consumer.

macOS arm64 OpenGL/CGL is **CI-tested** (build, headless tests, benchmarks) but is not a released
payload and has no rolling asset; its leg uses the Actions cache or a source build:

```bash
# CGL/OpenGL: LUME_BACKEND=auto resolves to opengl
./scripts/build-thirdparty.sh
./scripts/build.sh
```

## Limitations

- **Linux Vulkan is unavailable.** The pinned Tgfx revision has no X11 `VulkanWindow`;
  `thirdparty/CMakeLists.txt` refuses `LUME_BACKEND=vulkan` on non-Apple Unix.
- **Vulkan and D3D12 are Windows-only adapters.** CD builds their native payloads and ships variant
  archives; runtime smoke tests remain local, and OpenGL remains the release-verified default.
- **macOS is CI-tested but not released.** OpenGL/CGL builds and runs the headless tests on arm64
  CI; no payload is embedded or published, and real window/surface presentation is not exercised.
  Metal is an explicit experimental opt-in that shares the shaderc/SPIRV-Cross payload and is not
  built in CI.
- **Release exclusions are intentional.** Linux Vulkan, macOS OpenGL, and macOS Metal are recorded in
  `release-matrix.json`; the default archive and mcpp-index descriptor stay OpenGL, and macOS consumers
  supply their own native tree.
