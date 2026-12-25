# 图形后端

Lume 在配置原生第三方栈时选择**一个 Tgfx 后端**。平台与后端记录在所选安装树的 `lume_backend.txt` 中；`build.mcpp` 读取该标记，定义 `LUME_BACKEND_*` 和 `TGFX_USE_*`，并只链接该后端的库。平台适配器暴露不透明的原生 surface；`tgfx_bridge_*` 翻译单元拥有所有 Tgfx 窗口类型。`LUME_BACKEND` 只配置原生栈，**不配置** Lume 模块构建。可从[支持矩阵](#支持矩阵)开始，或直接跳到[构建](#构建)；安装树的解析规则见[打包文档](./packaging.md)。

## 支持矩阵

| 平台 | `LUME_BACKEND` | 原生接口 | 自动化覆盖 | 发布产物 |
| --- | --- | --- | --- | --- |
| Linux x64 | `opengl`（默认） | EGL/OpenGL ES + X11 | CI 与 CD：构建、测试、基准测试、`check-package.sh`；合并后沙箱 | 默认归档 + `linux-x64-gl` |
| Windows x64 | `opengl`（默认） | WGL/OpenGL，MinGW GCC 16.2 | CI 与 CD：构建、测试、基准测试；CD payload 上传；合并后沙箱 | 默认归档 + `windows-x64-gl` |
| Windows x64 | `vulkan` | Vulkan，MinGW GCC 16.2 | CD：原生 payload 构建与校验；运行时冒烟测试在本地 | `windows-x64-vulkan` |
| Windows x64 | `d3d12` | D3D12，MinGW GCC 16.2 | CD：原生 payload 构建与校验；运行时冒烟测试在本地 | `windows-x64-d3d12` |
| Linux | `vulkan` | 不可用：没有 X11 `VulkanWindow` | 配置阶段拒绝 | 已排除 |
| macOS arm64 | `opengl` | CGL/OpenGL | CI：原生构建、无头测试、基准测试 | 无（仅 CI，不发布） |
| macOS arm64 | `metal` | 显式启用；需要着色器 payload | 无（实验性，不在 CI 中构建） | 无（实验性） |

`thirdparty/CMakeLists.txt` 接受 `auto`、`opengl`、`vulkan`、`d3d12` 和 `metal`；**`auto` 在所有平台上都解析为 `opengl`**。它会在非 Apple Unix 上拒绝 `vulkan`、在 Windows 之外拒绝 `d3d12`、在 Apple 之外拒绝 `metal`。Linux Vulkan 在当前锁定的 Tgfx 版本中没有 X11 `VulkanWindow` 表面，因此 Linux 仍使用 EGL/OpenGL。

::: warning Linux Vulkan 与 macOS 支持
**Linux Vulkan 不可用**，不发布相关产物。**macOS OpenGL/CGL 已在 arm64 上由 CI 构建与测试**，但**不是发布 payload**，发布包也不附带其 payload（Metal 仍属实验性且不在 CI 中构建）。详见[限制](#限制)。
:::

## 后端如何选择

`scripts/build-thirdparty.sh` 与 `thirdparty/CMakeLists.txt` 读取 `LUME_BACKEND`，并把解析后的值写入 `<install>/lume_backend.txt`（`LUME_INSTALL_DIR`，默认 `thirdparty/_install`）。键值标记为两行：

```text
platform=windows
backend=d3d12
```

`build.mcpp` 读取该标记，**从不读取 `LUME_BACKEND`**。`platform` 必须等于 `mcpp::target_os()`（`windows`、`linux` 或 `macos`），`backend` 必须在该平台有桥接（`windows=opengl/vulkan/d3d12`、`linux=opengl`、`macos=opengl/metal`）。缺少行、未知键、重复键、平台不匹配或不支持的组合都会导致构建错误并指出违规标记。标记缺失或为空仍表示 OpenGL；旧的单行后端名（`opengl`、`vulkan`、`d3d12` 或 `metal`）仍可读取。要为某个后端构建 Lume，请通过 `LUME_INSTALL_DIR` 传入匹配的安装树；不要为 `build.sh` 或使用方设置 `LUME_BACKEND`。`scripts/check-backend-marker.sh <install-dir|marker-file> <platform> <backend>` 在构建程序之外执行相同检查。见[打包文档](./packaging.md#构建程序约定)。

在 MinGW 上，**非 OpenGL 构建会强制包含 `thirdparty/shims/mingw_prelude.h`**。Tgfx 假定 Microsoft SDK 的头文件包含顺序，而 MinGW 的 `<basetyps.h>` 和 `<rpc.h>` 宏会与 Tgfx 标识符冲突；MinGW 的 OpenGL 构建不使用该前置头文件。**链接库按后端选择**：只有 `opengl` 链接 `opengl32`；只有 `d3d12` 链接 `d3d12`、`dcomp`、`d3dcompiler` 和 `dxgi`；Vulkan 使用 volk 动态加载，两者都不链接。所有 Windows 后端共享通用的 Win32/Tgfx 导入库，因此缺少 `dcomp`/D3D12 归档不会被其他后端的链接集掩盖。

## 平台与后端桥接

`platform/platform.h` 只声明平台层的 `PlatformWindow`；其 `NativeSurface()` 返回 `PlatformNativeSurface{kind, handle}`（`platform/platform_surface.h`），不出现任何 Tgfx 类型。`src/embedder/tgfx_bridge.cpp` 用固定的兼容性表校验编译后端与 surface 的 `NativeSurfaceKind`，再调用 `build.mcpp` 选择的平台/后端翻译单元（`tgfx_bridge_<platform>_<backend>.cxx`）。窗口创建运行在 `PlatformWindow::RunOnWindowThread` 中，这是 macOS AppKit 的要求。不支持的组合或缺失 handle 会在任何 Tgfx 调用之前 fail closed 并记录消息。包含约定明确：桥接翻译单元在全局模块片段中先包含 `tgfx/gpu/Window.h`，再包含桥接头文件；测试可通过私有的 `embedder/tgfx_bridge_test_seam.h` 替换后端工厂，而无需改动平台假实现。

Vulkan、D3D12 和 Metal 在运行时把 GLSL 转换为 SPIR-V/HLSL/MSL，并链接 **shaderc**（含 glslang 和 SPIRV-Tools）、**SPIRV-Cross**，以及（对 Vulkan）**Vulkan-Headers、volk 和 VulkanMemoryAllocator**。`scripts/fetch-backend-deps.sh <backend>` 把锁定版本的检出获取到 `thirdparty/tgfx/third_party/`；提交来自 `thirdparty/tgfx/DEPS`，shaderc 的嵌套依赖遵循其自身的 `DEPS`。该脚本还会为**每个**后端（包括 `opengl`/`auto`）把 Tgfx 的 **FreeType** 锁定版本（`2.14.3`，`0a0221a1`）获取到 `thirdparty/tgfx/third_party/freetype`；Lume 没有独立的 `thirdparty/freetype` 子模块。`scripts/build-thirdparty.sh` 会为每个后端调用该脚本，而 OpenGL/`auto` 无需着色器 payload。Tgfx 从该锁定目录编译其 FreeType 矢量后端；FreeType 2.14.3 在 Apple Clang `-Werror` 下可干净编译（旧版针对 `FTPath.cpp` 的 `-Wno-error` 规避已移除）。

## CI/CD 覆盖范围

| 工作流 | 触发条件 | 覆盖范围 |
| --- | --- | --- |
| `ci.yml` -> `build.yml` | 非文档改动推送/PR、夜间计划、手动 | Linux + Windows + macOS arm64 OpenGL：原生栈、Lume 构建、测试、发布基准测试；Linux `check-package.sh` |
| `ci.yml` `sandbox-consistency` | 推送 `main`、`v*` 标签、手动 | 在全新 mcpp home 中验证 Linux + Windows 公共默认包；发布前输出 `SKIP` |
| `cd.yml` `build` -> `build.yml` | CD | Linux + Windows + macOS arm64 OpenGL；Linux/Windows 上传 `lume-linux-payload` 和 `lume-windows-payload`，macOS 不上传；Linux `check-package.sh` |
| `cd.yml` `payloads` -> `backend-payloads.yml` | CD | Windows Vulkan + D3D12 原生栈；校验标记和着色器归档；上传 `lume-payload-windows-x64-vulkan` 和 `lume-payload-windows-x64-d3d12` |
| `payloads.yml` | 影响原生输入的 `main` 推送、手动 | 在 `native-rolling` 上为四个 Linux/Windows 变体发布滚动 `native-<variant>.tar.zst`；仅构建 payload（无 macOS 资源） |

Linux、Windows 或 macOS OpenGL 环节失败**或** Windows Vulkan/D3D12 payload 环节失败，都**会阻止发布**。CD 不会为 Vulkan/D3D12 构建 Lume 或运行 Lume 测试：`backend-payloads.yml` 构建原生栈并校验其安装标记与归档，发布则打包这些目录树。PR CI 运行 Linux/Windows/macOS OpenGL 矩阵。macOS 没有滚动 payload，因此其环节始终使用 Actions 缓存或源码构建；其测试是无头的（假窗口 seam），不需要显示器或 GPU 呈现。

## 本地验证与自动化验证

- **Linux 与 Windows OpenGL** 是自动化运行时路径：CI/CD 构建原生栈和 Lume，运行测试与基准测试；Linux 运行 `check-package.sh`；`sandbox-consistency` 在两个平台上使用公共默认包。它们是**经发布验证的默认后端**。
- **macOS arm64 OpenGL/CGL** 由 CI 构建并验证（原生栈、Lume 构建、无头测试、基准测试，Apple Clang）；它是**仅 CI 的门禁**，不是发布 payload。测试使用无头假窗口 seam，因此 CI 不实际执行真实 Cocoa 窗口/表面呈现。适配器不再只是格式检查；Metal 仍属实验性且不在 CI 中构建。
- **Windows Vulkan 与 D3D12** 原生栈由 CD 构建并校验。在 v0.2.1 迭代中，两者都使用锁定版本的 payload 与 MinGW 工具链构建，并在本地用库及其包使用方做了冒烟测试；**运行时冒烟测试仍只在本地进行**，不属于 PR CI。
- **macOS** 有 CI 构建/测试环节，但没有 payload。`platform/macos.mm` 在 CI 中用 Apple Clang 编译并运行无头测试；真实窗口/表面呈现与 Metal 仍**尚未验证**。

## 构建

前置条件为 mcpp 2026.12.18.1、GCC 16.2（Windows 上为 MinGW GCC 16.2）、CMake 3.20+ 与 Bash（Windows 上使用 MSYS2 MINGW64 或 Git Bash）。在 macOS 上请使用 Apple Silicon 主机，并准备 CMake 与 Xcode Command Line Tools；mcpp 的 macOS wheel 仅支持 arm64。先构建原生栈，再让 Lume 使用同一安装树构建。

::: tip 隔离非默认安装树
**为非默认后端使用独立目录**，确保其 `lume_backend.txt` 标记绝不会与 OpenGL 混淆。
:::

Linux 或 Windows/MinGW 上的 OpenGL（默认）：

```bash
./scripts/bootstrap.sh
./scripts/build-thirdparty.sh
./scripts/build.sh
./scripts/test.sh
```

Windows Vulkan：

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

D3D12 使用相同步骤，只需把参数改为 `LUME_BACKEND=d3d12`、`thirdparty/_build-d3d12` 和 `thirdparty/_install-d3d12`。

`LUME_PYTHON` 让 CMake 指向用于生成 shaderc 构建版本的 Python；**在 Windows 上构建非 OpenGL 后端时必须显式设置**。在 Linux/macOS 上，会自动找到 `PATH` 中的 `python3` 或 `python`。`LUME_BUILD_JOBS` 设置原生构建并行度（**默认：检测到的 CPU 数上限为 8**）。`scripts/check-package.sh` 会把 `LUME_INSTALL_DIR`/`LUME_THIRDPARTY_DIR` 传给其使用方。

::: warning macOS 不是发布 payload
**macOS arm64 OpenGL/CGL 已经过 CI 验证**（构建、无头测试、基准测试），但不是发布 payload，也没有滚动资源；其环节使用 Actions 缓存或源码构建。
:::

```bash
# CGL/OpenGL：LUME_BACKEND=auto 解析为 opengl
./scripts/build-thirdparty.sh
./scripts/build.sh
```

## 限制

- **Linux Vulkan 不可用。** 当前锁定的 Tgfx 版本没有 X11 `VulkanWindow`；`thirdparty/CMakeLists.txt` 会在非 Apple Unix 上拒绝 `LUME_BACKEND=vulkan`。
- **Vulkan 和 D3D12 是仅限 Windows 的适配器。** CD 会构建其原生 payload 并发布变体归档；运行时冒烟测试仍只在本地进行，OpenGL 仍是经发布验证的默认后端。
- **macOS 经 CI 测试但不发布。** OpenGL/CGL 在 arm64 CI 上构建并运行无头测试；不内嵌或发布 payload，也不实际执行真实窗口/表面呈现。Metal 需要显式启用，共享 shaderc/SPIRV-Cross payload，仍属实验性且不在 CI 中构建。
- **发布排除项是有意为之。** Linux Vulkan、macOS OpenGL 和 macOS Metal 记录在 `release-matrix.json` 中；默认归档和 mcpp-index descriptor 保持 OpenGL，macOS 使用方需自带原生目录树。
