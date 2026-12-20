# Graphics backends

Lume selects **one Tgfx backend** when the native thirdparty stack is configured. The backend is
recorded in `lume_backend.txt` in the selected install tree; `build.mcpp` reads that marker, defines
`LUME_BACKEND_*` and `TGFX_USE_*`, and links the matching archives. `LUME_BACKEND` configures only the
native stack, **not** the Lume module build. Start with the [support matrix](#support-matrix) or jump
to [Build](#build); see [packaging.md](packaging.md) for install-tree resolution.

## Support matrix

| Platform | `LUME_BACKEND` | Native surface | Automated coverage | Release asset |
| --- | --- | --- | --- | --- |
| Linux x64 | `opengl` (default) | EGL/OpenGL ES + X11 | CI and CD: build, tests, benchmarks, `check-package.sh`; post-merge sandbox | default archive + `linux-x64-gl` |
| Windows x64 | `opengl` (default) | WGL/OpenGL, MinGW GCC 16.2 | CI and CD: build, tests, benchmarks; CD payload upload; post-merge sandbox | default archive + `windows-x64-gl` |
| Windows x64 | `vulkan` | Vulkan, MinGW GCC 16.2 | CD: native payload build and verification; runtime smoke local | `windows-x64-vulkan` |
| Windows x64 | `d3d12` | D3D12, MinGW GCC 16.2 | CD: native payload build and verification; runtime smoke local | `windows-x64-d3d12` |
| Linux | `vulkan` | Unavailable: no X11 `VulkanWindow` | Refused at configure | Excluded |
| macOS | `opengl` | CGL; experimental adapter shell | None | None (experimental) |
| macOS | `metal` | Explicit opt-in; shader payload required | None | None (experimental) |

`thirdparty/CMakeLists.txt` accepts `auto`, `opengl`, `vulkan`, `d3d12`, and `metal`;
**`auto` resolves to `opengl` on every platform**. It refuses `vulkan` on non-Apple Unix, `d3d12`
outside Windows, and `metal` outside Apple. Linux Vulkan has no X11 `VulkanWindow` surface in the pinned
Tgfx revision, so Linux stays on EGL/OpenGL.

## How the backend is selected

`scripts/build-thirdparty.sh` and `thirdparty/CMakeLists.txt` read `LUME_BACKEND` and write the resolved
value to `<install>/lume_backend.txt` (`LUME_INSTALL_DIR`, default `thirdparty/_install`). `build.mcpp`
reads that marker, **never `LUME_BACKEND`**: an absent or empty marker means OpenGL, while an unknown
non-empty marker is a build error naming the allowed values. To build Lume for a backend, pass the
matching install tree with `LUME_INSTALL_DIR`; do not set `LUME_BACKEND` for `build.sh` or for a
consumer. See [packaging.md](packaging.md#build-program-contract).

On MinGW, **non-OpenGL builds force-include `thirdparty/shims/mingw_prelude.h`**. Tgfx assumes Microsoft
SDK include order, while MinGW's `<basetyps.h>` and `<rpc.h>` macros collide with Tgfx identifiers; the
OpenGL MinGW build does not use the prelude. D3D12 also needs `dcomp` and `d3dcompiler`:
`scripts/build-thirdparty.sh` locates `libdcomp.a` for MinGW, and `build.mcpp` links `d3d12`, `dcomp`,
and `d3dcompiler` when the marker is `d3d12`.

Vulkan, D3D12, and Metal translate GLSL to SPIR-V/HLSL/MSL at runtime and link **shaderc** (with glslang
and SPIRV-Tools), **SPIRV-Cross**, and, for Vulkan, **Vulkan-Headers, volk, and VulkanMemoryAllocator**.
`scripts/fetch-backend-deps.sh <backend>` fetches the pinned checkouts into
`thirdparty/tgfx/third_party/`; commits come from `thirdparty/tgfx/DEPS`, and shaderc's nested
dependencies follow its own `DEPS`. `scripts/build-thirdparty.sh` calls the script for every backend
other than `opengl`/`auto`; OpenGL and `auto` need no shader payload.

## CI/CD coverage

| Workflow | Trigger | Coverage |
| --- | --- | --- |
| `ci.yml` -> `build.yml` | Non-doc push/PR, nightly, manual | Linux + Windows OpenGL: native stack, Lume build, tests, release benchmarks; Linux `check-package.sh` |
| `ci.yml` `sandbox-consistency` | Push to `main`, `v*` tag, manual | Linux + Windows public default package in a fresh mcpp home; `SKIP` until published |
| `cd.yml` `build` -> `build.yml` | CD | Linux + Windows OpenGL; uploads `lume-linux-payload` and `lume-windows-payload`; Linux `check-package.sh` |
| `cd.yml` `payloads` -> `backend-payloads.yml` | CD | Windows Vulkan + D3D12 native stacks; verifies marker and shader archives; uploads `lume-payload-windows-x64-vulkan` and `lume-payload-windows-x64-d3d12` |
| `payloads.yml` | Native-input pushes to `main`, manual | Rolling `native-<variant>.tar.zst` for all four variants on `native-rolling`; builds payloads only |

A failed Linux/Windows OpenGL leg **or** a failed Windows Vulkan/D3D12 payload leg
**blocks publication**. CD does not build Lume or run Lume tests for Vulkan/D3D12:
`backend-payloads.yml` builds the native stacks and verifies their installed markers and archives, and
the release packages those trees. PR CI runs only the Linux/Windows OpenGL matrix.

## Verified locally vs automated

- **Linux and Windows OpenGL** are the automated runtime paths: CI/CD build the native stack and Lume,
  run tests and benchmarks; Linux runs `check-package.sh`; `sandbox-consistency` consumes the public
  default package on both platforms. These are the **release-verified defaults**.
- **Windows Vulkan and D3D12** native stacks are built and verified by CD. In the v0.2.1 iteration both
  were built with the pinned payloads and the MinGW toolchain and smoke-tested locally with the library
  and its package consumer; **runtime smoke tests remain local** and are not part of PR CI.
- **macOS** has no CI job or payload. `platform/macos.mm` is format-checked on Linux and is a clang-tidy
  exclusion, but has not been run on a real macOS host; CGL/Metal surface creation and presentation
  are **unverified**.

## Build

Prerequisites are mcpp 2026.12.18.1, GCC 16.2, CMake 3.20+, and Bash (MSYS2 MINGW64 or Git Bash on
Windows). Build the native stack, then Lume against the same install tree; keep non-default trees
separate so a marker can never be confused with OpenGL.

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

macOS is **experimental and not built in CI**; treat these commands as intended configuration, not a
verified run:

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
- **macOS is experimental.** No CI job and no embedded payload; `platform/macos.mm` is format-checked
  but unverified on a real host. Metal is an explicit opt-in that shares the shaderc/SPIRV-Cross payload
  and is not built in CI.
- **Release exclusions are intentional.** Linux Vulkan, macOS OpenGL, and macOS Metal are recorded in
  `release-matrix.json`; the default archive and mcpp-index descriptor stay OpenGL, and macOS consumers
  supply their own native tree.
