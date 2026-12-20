# Graphics backends

Lume selects one Tgfx backend when the native thirdparty stack is configured.
The backend is recorded in `lume_backend.txt` in the selected install tree, which
`build.mcpp` reads to define `LUME_BACKEND_*` and link the matching libraries.
`build.mcpp` selects `thirdparty/_install-windows` on Windows when that tree
exists; otherwise it uses `thirdparty/_install`, unless `LUME_INSTALL_DIR`
overrides the prefix. `LUME_BACKEND` configures the native stack; it does not
configure the Lume module build. An absent or empty marker means OpenGL; an
unknown non-empty marker is a build error naming the allowed values (opengl,
vulkan, d3d12, metal) instead of silently selecting OpenGL.

## Support matrix

| Platform | Backend | Status |
| --- | --- | --- |
| Linux | OpenGL ES / EGL + X11 | default, CI-tested, shipped as default + `linux-x64-gl` artifact |
| Windows | OpenGL / WGL | default, CI-tested (MinGW), shipped as default + `windows-x64-gl` artifact |
| Windows | Vulkan | CD-built payload, shipped as `windows-x64-vulkan` artifact |
| Windows | D3D12 | CD-built payload, shipped as `windows-x64-d3d12` artifact |
| macOS | OpenGL / CGL | adapter shell under `platform/macos.mm`; not built in CI |
| macOS | Metal | explicit opt-in; needs the shader payload; not built in CI |

Linux Vulkan is not available in the current Tgfx revision: `VulkanWindow` has
Win32, Android, and OHOS constructors but no X11 surface constructor. Linux
therefore stays on EGL/OpenGL.

## Continuous integration

[.github/workflows/ci.yml](../.github/workflows/ci.yml) covers the OpenGL paths
on two platforms:

- **Linux:** lint (`scripts/check-version.sh`, `scripts/check-ascii.sh`,
  `scripts/format.sh --check`), clang-tidy, native thirdparty build, Lume build,
  tests, release benchmark budgets, and `scripts/check-package.sh`.
- **Windows/MinGW:** the `windows` job runs under MSYS2 MINGW64, builds the
  native stack with the default OpenGL backend (MinGW Makefiles), builds Lume,
  runs the tests, and enforces the release benchmark budgets headlessly. The
  Windows job does not run the lint, tidy, or package-consumer steps.

The reusable build matrix (`.github/workflows/build.yml`) runs Linux and
Windows from one definition, used by both CI and CD. Its Windows/MinGW leg
builds the native stack with the mcpp MinGW GCC 16.2 toolchain (OpenGL, MinGW
Makefiles), builds Lume, runs the tests and budgets, and uploads its
`thirdparty/_install` tree as `lume-windows-payload` for the release archive,
where it is stored as `thirdparty/_install-windows`. A Windows failure blocks a
tag release. The Linux leg also runs `check-package.sh`; its OpenGL tree is
`thirdparty/_install`.

There is no macOS CI job. The macOS job was removed because the pinned Tgfx
revision trips Apple Clang's `-Werror` on FreeType pointer signedness, and the
adapter shell in `platform/macos.mm` has not been exercised on a real macOS
host. `platform/macos.mm` is still format-checked on Linux by
`scripts/format.sh`. Re-enable a macOS job once a fixed Tgfx revision lands and
the adapter has been verified. `platform/macos.mm` is not part of the tidy pass
(Objective-C++ is a documented tidy exclusion).

## Verified locally

The Windows Vulkan and D3D12 paths were built with the pinned payloads and the
MinGW toolchain. Both backends are smoke-tested locally with the library and
its package consumer. CD's `backend-payloads.yml` builds their native payloads
for the release artifacts; PR CI still runs the Linux/Windows OpenGL validation
matrix, and Vulkan/D3D12 runtime smoke tests remain local.

The MinGW prelude at `thirdparty/shims/mingw_prelude.h` is required for the
Vulkan and D3D12 paths: Tgfx assumes the Microsoft SDK include order, while
MinGW's `<basetyps.h>`/`<rpc.h>` define macros that collide with Tgfx
identifiers. The OpenGL MinGW build does not use the prelude.

## Why extra payloads are needed

Tgfx compiles GLSL to SPIR-V/HLSL/MSL at runtime for Vulkan, D3D12, and Metal.
Those paths link:

- shaderc, with glslang and SPIRV-Tools;
- SPIRV-Cross;
- Vulkan-Headers, volk, and VulkanMemoryAllocator for Vulkan.

They live inside the `thirdparty/tgfx` submodule worktree, so they are fetched
by `scripts/fetch-backend-deps.sh` rather than tracked as Lume submodules. Every
commit is pinned to the value in `thirdparty/tgfx/DEPS`.

## Build

Windows Vulkan:

```bash
LUME_BACKEND=vulkan \
LUME_PYTHON=/path/to/python.exe \
./scripts/build-thirdparty.sh
```

Windows D3D12:

```bash
LUME_BACKEND=d3d12 \
LUME_PYTHON=/path/to/python.exe \
./scripts/build-thirdparty.sh
```

`LUME_PYTHON` is only a build-time requirement for shaderc's build-version
generation. A normal `python3` on Linux/macOS is found automatically.

The script fetches the pinned payloads, configures Tgfx with the selected
backend, and installs the static shaderc/SPIRV-Cross archives next to `tgfx.a`.
Use `LUME_BUILD_DIR` and `LUME_INSTALL_DIR` to keep backend trees separate from
the default OpenGL install:

```bash
LUME_BUILD_DIR=thirdparty/_build-vulkan \
LUME_INSTALL_DIR=thirdparty/_install-vulkan \
LUME_BACKEND=vulkan LUME_PYTHON=/path/to/python.exe \
./scripts/build-thirdparty.sh
```

Then build Lume against the same install tree. `LUME_BACKEND` configures the
native stack only; `build.mcpp` reads the backend from
`<LUME_INSTALL_DIR>/lume_backend.txt`, so name the install tree again:

```bash
LUME_INSTALL_DIR=thirdparty/_install-vulkan ./scripts/build.sh
LUME_INSTALL_DIR=thirdparty/_install-vulkan ./scripts/check-package.sh
```

`scripts/check-package.sh` requires a clean working tree and fails closed. The
environment variables apply to the package check just as they do to `build.sh`;
for example, to exercise a non-default install tree:

```bash
# Use the Vulkan tree built above; the consumer check still needs tgfx.a.
LUME_INSTALL_DIR=thirdparty/_install-vulkan ./scripts/check-package.sh
```

Set `LUME_THIRDPARTY_DIR` as well when the thirdparty root itself is not
`<repo>/thirdparty`. Without the variables the check uses `thirdparty/_install`,
which is the Linux OpenGL tree that CI builds.

## Current limitations

- **No macOS build in CI.** The pinned Tgfx revision trips Apple Clang's
  `-Werror` on FreeType pointer signedness, and the adapter shell in
  `platform/macos.mm` has not been compiled or run on a real macOS host. The
  AppKit window and the Tgfx surface (CGL render target) are created through a
  synchronous main-thread hook; `Application` pumps the Cocoa main queue while
  the render thread starts, creates a surface, and waits for frame
  presentation. The macOS adapter is retained and format-checked on Linux; real
  CGL/Metal surface creation and presentation remain unverified until a macOS
  host runs them.
- **Vulkan and D3D12 are Windows adapters.** Linux Vulkan needs an X11
  `VulkanWindow`, which Tgfx does not expose. CD builds Windows Vulkan/D3D12
  payloads and ships them as `windows-x64-vulkan` / `windows-x64-d3d12` variant
  archives; runtime smoke tests for those backends remain local, while OpenGL
  remains the CI-runtime-tested backend.
- **Metal is an explicit macOS opt-in** and shares the shaderc/SPIRV-Cross
  payload; it is not built in CI.
- **Release payloads cover Linux/Windows OpenGL plus Windows Vulkan/D3D12.**
  The default archive carries the Linux EGL/X11 tree in `thirdparty/_install`
  and the Windows MinGW/WGL tree in `thirdparty/_install-windows`; variant
  archives carry one matching `thirdparty/_install` for `linux-x64-gl`,
  `windows-x64-gl`, `windows-x64-vulkan`, or `windows-x64-d3d12`. Linux Vulkan
  and macOS are excluded by design; macOS consumers must supply their own
  native tree.
- **OpenGL remains the release-verified default backend.** Linux EGL/X11 and
  Windows/MinGW WGL are the CI-runtime-tested paths; the default archive and
  mcpp-index descriptor stay OpenGL.


