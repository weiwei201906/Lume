# Graphics backends

Lume selects one Tgfx backend when the native thirdparty stack is configured.
The backend is recorded in `thirdparty/_install/lume_backend.txt`, which
`build.mcpp` reads to define `LUME_BACKEND_*` and link the matching libraries.

## Support matrix

| Platform | Backend | Status |
| --- | --- | --- |
| Windows | OpenGL / WGL | default, verified locally |
| Linux | OpenGL ES / EGL + X11 | default, CI-tested |
| Windows | Vulkan | builds and runs with the pinned payloads |
| Windows | D3D12 | builds and runs with the pinned payloads |
| macOS | OpenGL / CGL | adapter shell under `platform/macos.mm` |
| macOS | Metal | explicit opt-in; needs the shader payload |

Linux Vulkan is not available in the current Tgfx revision: `VulkanWindow` has
Win32, Android, and OHOS constructors but no X11 surface constructor. Linux
therefore stays on EGL/OpenGL.

## Verified locally

The Windows Vulkan and D3D12 paths were built with the pinned payloads and the
MinGW GCC 16.1.0 toolchain. Both `LUME_BACKEND=vulkan` and
`LUME_BACKEND=d3d12` produced a `lume_calendar` that started the render thread and
exited cleanly after `--max_frames=3`.

The MinGW prelude at `thirdparty/shims/mingw_prelude.h` is required for both
paths: Tgfx assumes the Microsoft SDK include order, while MinGW's
`<basetyps.h>`/`<rpc.h>` define macros that collide with Tgfx identifiers.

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
mcpp run lume_calendar -- --max_frames=120
```

## Current limitations

- Vulkan and D3D12 are Windows adapters. Linux Vulkan needs an X11
  `VulkanWindow`, which Tgfx does not expose.
- Metal is an explicit macOS opt-in and shares the shaderc/SPIRV-Cross payload.
- The macOS AppKit window is created on the render thread and marshalled to
  the main queue; `Application` pumps the Cocoa main queue while the render
  thread starts and while waiting for frame presentation. CGL render-target
  creation still runs in the render loop and is the remaining macOS risk.
- The macOS CI job is temporarily disabled: the pinned Tgfx revision trips
  Apple Clang's pointer-sign errors in its FreeType path. The patch and
  upstream report are tracked separately; re-enable CI once a fixed Tgfx
  revision lands.
- OpenGL remains the release-verified backend.


