# 打包

Lume 以单个 mcpp 包发布：**`weiwei201906.lume` 版本 `0.2.1`**，每个发布产物都是**内嵌原生 payload 的源码归档**。请从[发布产物](#发布产物)选择归档，再按[从发布归档构建](#从发布归档构建)操作；后端支持见[图形后端](./backends.md)。

构建或打包需要 mcpp **2026.12.18.1**（CI 固定版本；`mcpplibs.os` 0.4.14 要求 mcpp >= 2026.12.13.1）、GCC 16.2、CMake 3.20+、Bash，以及带 `tomllib` 的 Python 3.11+（用于打包脚本）。`build.mcpp` 导入 `mcpplibs.os` **0.4.14**；仅用于构建的 `lume-mcpp-os-link` 包位于 `tools/mcpp-os-link`，提供绕过 mcpp `cfg(env = "msvc")` 缺陷的 Windows 链接参数，详见[架构](./architecture.md)。

## 包身份与内容

| 清单条目 | 值 |
| --- | --- |
| 包身份 | `weiwei201906.lume` |
| `[package] name` / `namespace` | `lume` / `weiwei201906` |
| `[package] version` | `0.2.1` |
| `[package] standard` / `license` | `c++23` / `GPL-3.0-or-later` |
| `[package] repo` | `https://github.com/weiwei201906/Lume` |
| `[lib] path` | `src/lume.cppm` |
| `[targets.lume]` | `kind = "lib"` |
| `[dependencies]` | `mcpplibs.cmdline = "0.7.0"` |
| `[build-dependencies]` | `mcpplibs.os = "0.4.14"`, `lume-mcpp-os-link` (`tools/mcpp-os-link`) |
| `[build]` | `include_dirs = ["src"]`; `cxxflags = -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion` |

Lume **仅提供库**：`mcpp.toml` 未声明程序目标，也**不发布预编译二进制**。使用方声明 `weiwei201906.lume` 后，mcpp 会从源码归档编译 Lume。

### 模块与兼容性契约

`mcpp.toml` 不列出模块：`[lib] path` 指定接口根，模块集合由 mcpp 推导，目前为 **26 个模块**。根模块 `lume` **重新导出十二个模块**：`lume.core`、`lume.config`、`lume.foundation`、`lume.render`、`lume.layout`、`lume.text`、`lume.widget.defaults`、`lume.animation`、`lume.gesture`、`lume.engine`、`lume.embedder` 和 `lume.app`。`lume.widget.defaults` 重新导出具体组件模块，并提供 `RegisterDefaultWidgets()`。其他模块可以导入，但**只有重新导出的接口属于兼容性契约**；组件 API 见[组件与输入](./widgets.md)。

## 发布产物

每次发布都会从 `target/dist/` 产出**八个产物**，并把全部八个附加到 GitHub Release：

| 产物 | 内容 |
| --- | --- |
| `weiwei201906.lume-0.2.1.tar.gz` | **默认**归档：源码，加上 Linux GL `_install` 与 Windows GL `_install-windows` |
| `weiwei201906.lume-0.2.1-linux-x64-gl.tar.gz` | 一份匹配的 `thirdparty/_install`（Linux x64，OpenGL/EGL） |
| `weiwei201906.lume-0.2.1-windows-x64-gl.tar.gz` | 一份匹配的 `thirdparty/_install`（Windows x64，WGL） |
| `weiwei201906.lume-0.2.1-windows-x64-vulkan.tar.gz` | 一份匹配的 `thirdparty/_install`（Windows x64，Vulkan） |
| `weiwei201906.lume-0.2.1-windows-x64-d3d12.tar.gz` | 一份匹配的 `thirdparty/_install`（Windows x64，D3D12） |
| `weiwei201906.lume.lua` | 默认归档的 Form A descriptor |
| `release-matrix.json` | 机器可读的发布矩阵 |
| `SHA256SUMS` | 五个归档、descriptor 与矩阵的 SHA-256 |

::: tip 选择正确的归档
**默认归档** `weiwei201906.lume-0.2.1.tar.gz` 是 mcpp-index 包，同时携带 Linux 与 Windows 的 OpenGL payload；只面向单一平台或后端时，请选择对应的变体归档（`-linux-x64-gl`、`-windows-x64-gl`、`-windows-x64-vulkan` 或 `-windows-x64-d3d12`）。
:::

默认归档是 **mcpp-index 包**；变体归档是额外的发布产物。默认归档保留向后兼容的布局（Linux GL 位于 `thirdparty/_install`，Windows GL 位于 `thirdparty/_install-windows`）。每个变体的名称为 `weiwei201906.lume-<version>-<variant>.tar.gz`，并在 `thirdparty/_install` 中携带**恰好一份**原生目录树：Linux GL、Windows GL、Windows Vulkan 或 Windows D3D12。

`release-matrix.json` 使用 schema 1，记录包、版本、提交、默认归档名称/SHA-256、descriptor 名称/SHA-256、`default_payloads`（`platform`、`backend`、`layout`、`marker`）、`variants`（`variant`、`platform`、`arch`、`backend`、`archive`、`payload_layout`、`payload_marker`、`sha256`）以及 `exclusions`。`SHA256SUMS` 覆盖**五个归档、descriptor 与矩阵清单**。

Form A descriptor 设置 `namespace = "weiwei201906"`、`name = "lume"`、仓库地址、GPL-3.0-or-later 许可证、`v${version}` 自动更新模式，以及引用默认归档及其 SHA-256 的 Linux、macOS 和 Windows 条目。

### 归档布局

每个归档都解压到顶层目录 `weiwei201906.lume-<version>/`（此处为 `weiwei201906.lume-0.2.1/`）。默认归档包含：

```text
weiwei201906.lume-0.2.1/
  .clang-format, .clang-tidy, .gitattributes, .gitignore, .gitmodules
  .github/（工作流、模板）
  CHANGELOG.md, LICENSE, README.md
  build.mcpp, mcpp.toml
  docs/, scripts/, src/, tests/, platform/, tools/mcpp-os-link/
  thirdparty/
    CMakeLists.txt, shims/, stubs/
    taitank/                 完整 Taitank 子树（不含 .git）
    _install/                Linux OpenGL/EGL 原生 payload
    _install-windows/        Windows MinGW OpenGL/WGL 原生 payload
  taitank-src/               thirdparty/taitank/src 的副本
```

变体归档具有相同的源码树，但**仅**包含 `thirdparty/_install/`（没有 `_install-windows`），其 `lume_backend.txt` 与变体的后端一致。原生依赖中只有 Taitank 以源码形式随附：`thirdparty/taitank/` 是不含 `.git` 的完整子树，`taitank-src/` 镜像 `thirdparty/taitank/src`。其余子模块不以源码形式随附；从零重建原生栈需要一个包含子模块的 git 检出，以及首次使用时联网获取的 Tgfx-DEPS 锁定 payload：每个后端都需要 FreeType，非 OpenGL 后端还需要着色器 payload（见[图形后端](./backends.md)）。FreeType 从 `thirdparty/tgfx/DEPS` 锁定的提交（2.14.3，`0a0221a1`）获取到 `thirdparty/tgfx/third_party/freetype`；Lume 没有独立的 `thirdparty/freetype` 子模块。

每个 payload 都包含 `lib/`、`include/` 和 `lume_backend.txt`。`lib/` 携带 `tgfx.a`、`liblume_pathkit.a`、`liblume_skcms.a`、`liblume_hwy.a`、`libfreetype.a`（由 Tgfx 锁定的 FreeType 2.14.3 构建）与 `libglog.a`；非 OpenGL payload 还携带 `libshaderc_combined.a` 和 SPIRV-Cross 归档。Linux 目录树在打包时补充 `X11/`、`GL/`、`EGL/`、`GLES2/`、`GLES3/` 和 `KHR/` 头文件，以及 `libX11`、`libXext`、`libEGL`、`libGLESv2`、`libGL`、`libcrypto` 共享库，因此干净的 Linux 使用方**无需安装匹配的 `-dev` 包**。Windows 目录树是 **MinGW/WGL** payload，不包含 X11/EGL/GLES 开发文件。

### 构建程序约定

`build.mcpp` 在模块构建之前运行，提供原生 include 路径、宏定义、链接输入和平台适配器。以下解析规则对归档以及 `path`/`git` 依赖同样适用：

- **第三方根目录：** 优先 `LUME_THIRDPARTY_DIR`；否则当 Lume 位于 `<project>/thirdparty/Lume` 且该父目录包含 `tgfx/include` 时使用 `../`；否则使用 `<package>/thirdparty`。
- **安装树：** 设置了 `LUME_INSTALL_DIR` 时使用该值；否则在 Windows 上，若 `<thirdparty>/_install-windows` 存在则使用它，否则使用 `<thirdparty>/_install`。显式的 `LUME_INSTALL_DIR` 会覆盖 Windows 的自动选择。
- **目录树缺失：** 若 `<install>/lib` 不存在，构建会在编译前以非零状态退出，错误信息会指明缺失的目录树，以及 `scripts/build-thirdparty.sh`、`LUME_INSTALL_DIR` 和 `LUME_THIRDPARTY_DIR` 三项补救措施。
- **后端：** 从 `<install>/lume_backend.txt` 读取，**而不是** `LUME_BACKEND`。键值标记为两行 `platform=<os>` 与 `backend=<backend>`；平台必须等于构建目标，后端必须在该平台有桥接。标记缺失或为空表示 OpenGL；旧的单行后端名仍可读取；未知值、缺失/重复键或平台/后端不匹配都会导致构建错误并指出违规标记。该标记定义 `LUME_BACKEND_*` 和 `TGFX_USE_*`，并只选择该后端的链接库；见[图形后端](./backends.md)。`scripts/check-backend-marker.sh <install-dir|marker-file> <platform> <backend>` 在 `build.mcpp` 之外执行相同校验。
- **Taitank：** 存在 `<thirdparty>/taitank/src` 时将其编译进库，否则使用 `<package>/taitank-src`。
- **适配器：** 从 `platform/win32.cpp`、`platform/linux.cpp`、`platform/macos_bridge.cpp` 加 `platform/macos.mm`、或 `platform/stub.cpp` 中**恰好选择一个**。
- **链接输入：**`tgfx.a` 后接各供应商归档；每个非 OpenGL 后端都包含 SPIRV-Cross 和 `libshaderc_combined.a`；平台库（Win32/D3D、X11/EGL/GLESv2 或 macOS framework）；在 MinGW 上还会加入 `-Wl,--allow-multiple-definition`。

## 发布流水线

[.github/workflows/cd.yml](https://github.com/weiwei201906/Lume/blob/main/.github/workflows/cd.yml) 在 **`v*` 标签推送**或**手动触发并指定发布标签**时运行。`release` 依赖所有上游作业，因此**任何构建或 payload 环节失败都会阻止发布**。

| 作业 | 依赖 | 输出 |
| --- | --- | --- |
| `preflight` | - | 校验标签与版本元数据、ASCII、格式和 clang-tidy；上传 `tidy-logs` |
| `build` | `preflight` | 为 Linux、Windows 与 macOS arm64 OpenGL 调用 `build.yml`：构建、测试、基准测试、Linux `check-package.sh`；Linux/Windows 上传 `lume-linux-payload` 和 `lume-windows-payload`，macOS 不上传 payload |
| `payloads` | `preflight` | 为 Windows Vulkan 与 D3D12 原生栈调用 `backend-payloads.yml`；上传 `lume-payload-windows-x64-vulkan` 和 `lume-payload-windows-x64-d3d12` |
| `release` | `preflight`、`build`、`payloads` | 打包、校验、上传并发布八个产物 |

`release` 作业把四份 payload 下载到 `thirdparty/_install`、`_install-windows`、`_install-vulkan` 和 `_install-d3d12`，然后运行 `scripts/package-matrix-release.sh`。它要求 `docs/release-notes/v<tag>.md` 非空（**没有 CHANGELOG 回退**），并将其作为 GitHub Release 正文。它会校验五个归档均存在、descriptor 能通过 `mcpp xpkg parse --all-os` 解析，以及 `sha256sum -c SHA256SUMS` 通过。随后上传 `lume-package-<version>` 产物，并用全部八个产物创建或更新发布；`release` 作业还会针对解析出的版本再次运行 `check-version.sh`。

### 版本元数据门禁

`scripts/check-version.sh [expected-version]` 校验同一版本出现在以下五处：

1. `mcpp.toml` 的 `[package].version`；
2. `src/config/config.cppm` 的 `kLumeVersion`；
3. `docs/release-notes/v<version>.md`，其第一行为 `# Lume v<version>`；
4. `CHANGELOG.md` 的顶部区段，即 `## [<version>]`；
5. README 的当前发布链接 `current release is [v<version>](docs/release-notes/v<version>.md)`。

CD 会传入解析出的标签，因此**与清单不一致的标签会在任何产物构建或发布之前失败**。

### 源码与归档构建

`scripts/make-source-archive.sh` 是**唯一的源码归档生产者**：它对已提交的 `HEAD` 运行 `git archive`，并加上 `weiwei201906.lume-<version>/` 前缀。mcpp 2026.12.18.1 的发布流水线存在 **sha256 哈希缺陷**，因此打包不使用 `mcpp publish`；`scripts/emit-xpkg.py` 生成 descriptor，再由 `mcpp xpkg parse` 校验。

`scripts/package-matrix-release.sh` 是 CD 唯一的归档生产者。它要求**工作区干净**、Python 3.11+ 以及全部四个 payload 目录，并校验 `VERSION`（可选；默认取 `mcpp.toml` 中的版本且必须与其一致）。它会清理过期输出，构建一份基础源码归档，用 Taitank 子树和 `taitank-src` 替换 git-archive 的子模块占位符，并校验每个 payload 标记和所需归档。随后校验每个打包后的目录树：payload 数量精确、Taitank 源码存在、没有 `thirdparty/taitank/.git`，并在 Linux 上校验其 X11 payload。它把 tar 元数据固定为发布提交并使用 `gzip -n`，因此**同一提交的重复运行会产生完全相同的归档字节**。descriptor 摘要、矩阵和 `SHA256SUMS` 会在暂存目录中校验，之后整个集合才移入 `target/dist`。

`scripts/package-release.sh` 是**独立的默认归档辅助脚本**：它运行 `make-source-archive.sh`，加入 `_install` 以及（存在时的）`_install-windows`，只写出 `weiwei201906.lume-<version>.tar.gz`。它不生成变体归档、`release-matrix.json` 或 `SHA256SUMS`。

### 滚动原生 payload

[.github/workflows/payloads.yml](https://github.com/weiwei201906/Lume/blob/main/.github/workflows/payloads.yml) 在相关的 `main` 推送和手动触发时，把类缓存的原生 payload 发布到 **`native-rolling`** 预发布。只有 `main` 会发布，且只有它的 `publish` 作业拥有 `contents: write`。四个产物对应发布变体；为兼容 `build.yml`，清单保留 OpenGL 键 `linux` 和 `windows` 不变：

| `native-payloads.json` 键 | 滚动产物 | 变体 |
| --- | --- | --- |
| `linux` | `native-linux-x64-gl.tar.zst` | `linux-x64-gl` |
| `windows` | `native-windows-x64-gl.tar.zst` | `windows-x64-gl` |
| `windows-vulkan` | `native-windows-x64-vulkan.tar.zst` | `windows-x64-vulkan` |
| `windows-d3d12` | `native-windows-x64-d3d12.tar.zst` | `windows-x64-d3d12` |

该预发布还包含 `native-payloads.json` 和覆盖四个归档与清单的 `SHA256SUMS`。每个归档都解压到顶层 `_install/`；请把它解压到检出的 `thirdparty/` 中，或将 `LUME_INSTALL_DIR` 指向解压出的 `_install`。清单记录源码提交、各环节 payload 键、编译器、CMake 版本、文件集哈希、子模块提交，以及各产物的 SHA-256 与大小。

::: info 滚动产物属于尽力而为的缓存
滚动产物**尽力而为、类似缓存**：产物缺失、过期或被拒绝只会增加构建时间，**不会影响正确性**。
:::

`build.yml` 按以下顺序解析原生第三方依赖：先使用滚动产物（要求其清单键与根据 runner OS、后端、编译器/CMake 版本、构建脚本、shim/stub 及固定子模块提交计算出的键一致，并**校验 SHA-256、`_install` 布局与 OpenGL 标记**），再使用以相同键索引的 **Actions 缓存**，最后运行 `scripts/build-thirdparty.sh`。缓存只在滚动产物未命中后恢复，只在源码构建成功后保存，滚动产物命中时绝不写入。

## 使用方检查

### 包使用方检查

`scripts/check-package.sh`（即 `scripts/check.sh --package`）针对构建目录树复现 mcpp-index CI 中可在仓库内完成的部分。它要求**工作区干净**、带 `tomllib` 的 Python 3.11+（`PYTHON`）、`mcpp`，以及 `LUME_INSTALL_DIR`（默认 `thirdparty/_install`）下包含 `tgfx.a` 的原生安装树；第三方根目录不是 `<repo>/thirdparty` 时请设置 `LUME_THIRDPARTY_DIR`。它采用 **fail closed** 策略：

1. 删除过期的 `*lume-<version>.tar.gz` 文件和 `target/dist/SHA256SUMS`。
2. 运行 `scripts/make-source-archive.sh`，并要求恰好有一个全新的非空 `*lume-<version>.tar.gz`。
3. 用 `scripts/emit-xpkg.py` 生成临时的 Form A descriptor，并用 `mcpp xpkg parse --all-os` 校验；descriptor 必须引用 `releases/download/v<version>/<asset>`。
4. 用 `sha256sum` 独立计算归档的 SHA-256（或使用从不调用生成器的 Python 回退实现），写出并校验 `target/dist/SHA256SUMS`，并要求恰好有一个 descriptor 摘要等于归档摘要。
5. 在 `${TMPDIR:-target}` 下创建临时**无头**使用方，声明 `weiwei201906.lume = { path = "<repo>" }`，导入 `lume` 和 `lume.widget.defaults`，并运行 `mcpp build && mcpp run`。它检查链式 `Options`/`Build` 工厂、一个已注册的 `Widget` 子类、`Column`/`Text`/`Button`/`TextField`、焦点与点击分发，以及布局边界和包含关系。

使用方**不会**启动原生窗口、渲染线程或 GPU 设备；它验证的是已发布的模块接口和无头组件行为。

### 合并后沙箱检查

`scripts/check-sandbox.sh` 是 [ci.yml](https://github.com/weiwei201906/Lume/blob/main/.github/workflows/ci.yml) 中 `sandbox-consistency` 作业（Linux 与 Windows）的**合并后公共包门禁**。它在推送到 `main`、`v*` 标签以及 `workflow_dispatch` 时运行，**不在拉取请求、夜间计划或 CD preflight 中运行**，因为公共索引条目与发布产物必须已经存在。

该脚本要求 mcpp 2026.12.18.1（可用 `MCPP_EXPECTED_VERSION` 覆盖），校验本地版本元数据，并初始化一个全新的隔离 `MCPP_HOME`。它通过 `mcpp self env --format json` 断言所有路径都位于沙箱内，并用 `mcpp self doctor` 检查 home 是否一致且自包含。随后它从头获取公共 mcpp-index descriptor 并检查：若 descriptor 缺失或未列出清单版本，则打印 **`SKIP` 并以 0 退出**；跳过的运行**不算通过**。否则，descriptor 必须为 Linux、Windows 和 macOS 给出预期的发布产物 URL 与 SHA-256；脚本会下载 Linux 归档并校验其 SHA-256。接着安装 gcc@16.2.0，运行 `mcpp new`，从公共索引添加 `weiwei201906.lume@<version>`（不使用路径或 git 依赖，也不覆盖索引），并构建、运行一个必须打印 **`lume-sandbox-ok`** 的无头使用方。只有全部通过后，它才报告 `PASS`。它绝不回退到路径或 git 依赖，也不使用仓库自身的缓存。设置 `LUME_KEEP_SANDBOX=1` 可检查沙箱；`PYTHON` 用于选择 Python。

## 从发布归档构建

解压默认归档并构建：在 Linux 上会自动选择 `thirdparty/_install`，在 Windows 上未设置 `LUME_INSTALL_DIR` 时会自动选择 `thirdparty/_install-windows`。两者都不需要覆盖变量，也不需要构建原生栈：

```bash
tar -xzf weiwei201906.lume-0.2.1.tar.gz
cd weiwei201906.lume-0.2.1
mcpp build
mcpp test
```

在 Windows 上请使用 **MSYS2 MINGW64 shell 和 mcpp MinGW GCC 16.2 工具链**。要构建**变体**，请将其解压到单独目录并使用相同命令；其唯一的 `thirdparty/_install` 和 `lume_backend.txt` 会在任一平台上选定后端：

```bash
mkdir -p /tmp/lume-vulkan
tar -xzf weiwei201906.lume-0.2.1-windows-x64-vulkan.tar.gz -C /tmp/lume-vulkan
cd /tmp/lume-vulkan/weiwei201906.lume-0.2.1
mcpp build
mcpp test
```

若要用检出中的源码搭配已解压的目录树构建，请将 `LUME_INSTALL_DIR` 指向该目录树（它会在所有平台上覆盖自动选择）：

```bash
export LUME_THIRDPARTY_DIR=/path/to/Lume/thirdparty
export LUME_INSTALL_DIR=/path/to/Lume/thirdparty/_install
mcpp build
mcpp test
```

::: warning macOS 没有内置 payload
**macOS** 使用方必须提供自己的原生 macOS 安装树，并设置 `LUME_INSTALL_DIR`（第三方根目录不同时还要设置 `LUME_THIRDPARTY_DIR`）；否则 `build.mcpp` 会在编译前以缺失目录树错误退出。**不要复用 Linux 或 Windows payload。** macOS arm64 OpenGL/CGL 在 CI 中构建并运行无头测试，但不是发布产物；详见[图形后端](./backends.md)。
:::

[v0.2.1 发布说明](./release-notes/v0.2.1.md)记录了该迭代的构建、测试和打包证据。

## 在下游项目中使用 Lume

声明依赖键 `weiwei201906.lume`。当发布 descriptor 在 `mcpp-index` 中发布后，请固定精确版本：

```bash
mcpp add weiwei201906.lume@0.2.1
```

索引发布是**外部发布步骤**；在索引收录该版本之前，请使用下面的清单写法。`target/dist/weiwei201906.lume.lua` 是默认归档的 Form A descriptor。

### 路径与 git 依赖

```toml
[dependencies]
weiwei201906.lume = { path = "../Lume" }
```

```toml
[dependencies]
weiwei201906.lume = { git = "https://github.com/weiwei201906/Lume.git", tag = "v0.2.1" }
```

`scripts/check-package.sh` 覆盖路径形式，`scripts/check-sandbox.sh` 覆盖公共索引形式。`path` 或 `git` 依赖意味着**在使用方的构建中从源码构建 Lume**。

### 源码依赖的原生依赖

使用方遵循 [build.mcpp 的解析规则](#构建程序约定)：第三方根目录依次取 `LUME_THIRDPARTY_DIR`、`<project>/thirdparty/Lume` 时的 `../`、`<dependency>/thirdparty`；安装树依次取 `LUME_INSTALL_DIR`、Windows 的 `_install-windows`、`_install`。后端来自所选目录树的 `lume_backend.txt`，**而不是**使用方环境中的 `LUME_BACKEND` 变量；请通过指定匹配的安装树来选择后端。实际使用时：

- **Linux 发布归档：** 内嵌 `_install`（OpenGL），无需设置变量。
- **Windows 发布归档：** 默认归档的 `_install-windows`（MinGW OpenGL）会被自动选中，变体归档唯一的 `_install` 也会被自动选中。用 `scripts/build-thirdparty.sh` 构建的原生 Windows 检出使用 `thirdparty/_install`，即 `_install-windows` 不存在时的回退项。
- **macOS：** 源码依赖需要原生 macOS 安装树；请设置 `LUME_INSTALL_DIR`，必要时设置 `LUME_THIRDPARTY_DIR`。不内嵌或发布任何 payload；macOS 仅作 CI 验证。
- **其他后端：** 将 `LUME_INSTALL_DIR` 指向从源码构建的 `thirdparty/_install-vulkan` 或 `_install-d3d12`。

没有安装树时，`build.mcpp` 会在编译前以非零状态退出并报告缺失目录树错误。

## 环境变量

| 变量 | 使用位置 | 含义 / 默认值 |
| --- | --- | --- |
| `LUME_BACKEND` | `build-thirdparty.sh`、CMake | 原生后端：`auto`（默认，解析为 `opengl`）、`opengl`、`vulkan`、`d3d12`、`metal`；写入 `lume_backend.txt`；**不配置 `build.mcpp`** |
| `LUME_PYTHON` | `build-thirdparty.sh` | 用于生成 shaderc 构建版本的 Python 可执行文件；回退到 `python3`，再回退到 `PATH` 上的 `python` |
| `LUME_BUILD_DIR` | `build-thirdparty.sh` | CMake 构建目录；默认 `<thirdparty>/_build` |
| `LUME_INSTALL_DIR` | `build-thirdparty.sh`、`build.mcpp`、`check-package.sh` | 原生安装前缀；默认 `<thirdparty>/_install`；在 `build.mcpp` 中覆盖 Windows `_install-windows` 自动选择 |
| `LUME_THIRDPARTY_DIR` | 脚本与 `build.mcpp` | 第三方根目录；默认 `<repo>/thirdparty` |
| `LUME_BUILD_JOBS` | `build-thirdparty.sh` | 原生构建并行度；默认使用检测到的 CPU 数并上限为 **8**；CI 使用 4 |
| `LUME_FORCE_DEPS` | `fetch-backend-deps.sh` | `1` 会替换现有的 payload 检出 |
| `LUME_LINUX_INCLUDE`、`LUME_LINUX_LIBDIR` | `build.mcpp` | 覆盖为 X11/EGL 添加的 Linux 主机 include/lib 目录 |
| `PYTHON` | `check-package.sh`、`check-sandbox.sh`、`package-matrix-release.sh`、`package-release.sh`、`make-source-archive.sh` | 带 `tomllib` 的 Python **3.11+**；默认 `python3`（部分脚本回退到 `python`）；不同于 `LUME_PYTHON` |
| `LUME_PAYLOAD_LINUX_GL`、`LUME_PAYLOAD_WINDOWS_GL`、`LUME_PAYLOAD_WINDOWS_VULKAN`、`LUME_PAYLOAD_WINDOWS_D3D12` | `package-matrix-release.sh` | payload 目录；默认 `thirdparty/_install`、`_install-windows`、`_install-vulkan`、`_install-d3d12` |
| `VERSION` | `package-matrix-release.sh` | 可选的预期版本；必须与 `mcpp.toml` 一致 |

## 限制

- **不发布预编译二进制。** 每个发布产物都是源码归档；使用方需自行编译 Lume。
- **macOS 需要自带原生目录树。** 不内嵌也不发布 macOS payload；macOS arm64 OpenGL/CGL 在 CI 中构建和测试，但使用方必须自行构建原生目录树并设置 `LUME_INSTALL_DIR`；不要复用 Linux 或 Windows payload。
- **Linux Vulkan 不可用。** 当前锁定的 Tgfx 版本没有 X11 `VulkanWindow`；`thirdparty/CMakeLists.txt` 会在非 Apple Unix 上拒绝 `LUME_BACKEND=vulkan`。
- **Windows Vulkan/D3D12 运行时未经 CI 测试。** CD 会构建并校验其原生 payload，再发布变体归档，但运行时冒烟测试仅在本地进行。OpenGL 是经 CI 运行时验证的默认后端。
- **重建原生栈需要子模块。** 归档内嵌 OpenGL payload 与 Taitank 源码，但不含其他子模块源码；重建原生栈需要一个包含子模块的 git 检出，以及首次使用时联网获取的 Tgfx-DEPS payload（每个后端都需要 FreeType；非 OpenGL 后端还需要着色器 payload）。
- **归档不是最小化的使用方分发包。** 它是已提交的 `HEAD` 加上 payload 与 Taitank，因此包含 `.github/`、`docs/`、`scripts/` 和 `tests/`。
- **发布自动化不会在干净的使用方环境中重建每个变体。** 它校验归档、标记、descriptor 与校验和。Linux 包检查针对构建目录树运行；`sandbox-consistency` 在 Linux 与 Windows 上于全新 mcpp home 中验证已发布的默认包。`backend-payloads.yml` 构建各 Windows Vulkan/D3D12 原生栈，并校验其标记与所需归档。

## 发布清单

1. 在全部五处元数据中设置版本，并新增 `docs/release-notes/v<version>.md`；运行 `./scripts/check-version.sh`。
2. 提交并确认 `git status --porcelain` 为空。
3. 在干净目录树上运行 `./scripts/check.sh --fast`、`./scripts/check.sh --tidy`、`./scripts/build.sh`、`./scripts/test.sh`、`./scripts/bench.sh` 和 `./scripts/check-package.sh`（或运行 `./scripts/check.sh --all` 完成其中大部分检查）。
4. 打标签并推送（`git tag -a v<version> -m "v<version>"`、`git push --tags`），或使用该标签手动运行 CD。
5. 确认 `preflight`、`build`、`payloads` 和 `release` 通过；GitHub Release 包含**八个产物**；默认归档包含两套 GL 目录树，每个变体恰好包含一份匹配的 `_install`。
6. 打开 `mcpp-index` 的拉取请求，从 `target/dist/weiwei201906.lume.lua` 添加 `pkgs/w/weiwei201906.lume.lua`。
7. 索引条目发布后，手动运行 CI（`workflow_dispatch`）或推送 `main`/`v*` 标签，使 `sandbox-consistency` 报告 **PASS**；`SKIP` 不算通过。
