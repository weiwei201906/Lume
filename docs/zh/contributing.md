# 参与 Lume 贡献

Lume 是用 **`mcpp`** 和 **GCC** 构建的 C++23 模块库。欢迎提交 issue 和拉取请求；请保持改动小而易于审阅。文档改动遵循[文档规范](./style.md)。

## 环境准备

依赖：**`mcpp` 2026.12.18.1**（CI 固定版本；`mcpplibs.os` 0.4.14 要求 >= 2026.12.13.1）、**GCC 16.2**、**CMake 3.20+**、**Bash**（Windows 上为 **Git Bash**）、**clang-format**、**clang-tidy**，以及已初始化的子模块。每个检出构建一次原生栈：

```bash
./scripts/bootstrap.sh
./scripts/build-thirdparty.sh
```

::: warning Windows 环境
Windows 上请使用 **MSYS2 MINGW64** shell 与 mcpp MinGW GCC 16.2 工具链。如果 mcpp 工具链二进制不在 `PATH` 中，请设置 `CC` 和 `CXX`；如果 CMake 找不到 `mingw32-make`，请设置 `CMAKE_MAKE_PROGRAM`。Windows CI 运行与 Linux 相同的无头测试。macOS arm64 也在 CI 中构建并运行同样的无头测试（OpenGL/CGL，不是发布 payload）；见[图形后端](./backends.md)。
:::

## 本地门禁

**`scripts/check.sh`** 是 CI 所运行门禁的唯一入口：

```bash
./scripts/check.sh --fast      # 版本元数据、ASCII、clang-format
./scripts/check.sh --tidy      # glog 头文件，然后 clang-tidy
./scripts/check.sh --package   # 源码归档、SHA-256、无头使用方
./scripts/check.sh --sandbox   # 合并后公共包检查
./scripts/check.sh --all       # fast、build、test、bench、tidy、package
```

要快速获得反馈，请运行 `./scripts/check.sh --fast`、`./scripts/build.sh` 和 `./scripts/test.sh`。`--tidy` 需要已初始化的子模块和来自 `scripts/build-thirdparty.sh` 的原生头文件；它会自行生成 glog 头文件。`--package` 要求 Git 工作区干净，因为它发布的是已提交的 `HEAD`；请先提交或暂存（stash）。`--sandbox` 要求当前版本已在公共 mcpp-index 中发布，且其发布产物已在 GitHub 上，因此不属于拉取请求 CI。

### Tidy

Tidy 是耗时最长的门禁。`LUME_TIDY_JOBS` 设置工作进程数（`1` 表示串行）；`LUME_TIDY_SHARD=0/2` 和 `1/2` 把翻译单元分到多个 CI 作业（两者合起来覆盖每个 TU），`LUME_TIDY_ONLY` 是本地子集过滤器，不能与差异选择同时使用。提议 tidy 改动时，请报告作业数和实际耗时。

拉取请求 CI 会把 `LUME_TIDY_DIFF_BASE` 设为 PR 基线 SHA，因此只运行受影响的翻译单元（`src/**` -> 库 unity TU，`tests/<name>.cpp` -> `tests_<name>`，被 lint 的 `platform/*.cpp` -> 对应 TU）。`tests/` 或 `platform/` 下共享或未映射的头文件、tidy 工具（`.clang-tidy`、`scripts/tidy.sh`、`scripts/check.sh`、`.github/workflows/**`），以及第三方或其工具的改动，都会回退到全量集合；没有受 lint TU 的差异会干净地跳过。

::: info Tidy 全量覆盖的计划
全量覆盖在以下时机运行：推送 `main` 与 `v*`、手动触发、CD preflight，以及**夜间计划（每日 03:17 UTC）**。本地预览可运行 `LUME_TIDY_DIFF_BASE=origin/main ./scripts/tidy.sh`；加上 `LUME_TIDY_DRY_RUN=1` 可只打印选择结果而不调用 clang-tidy。
:::

## 拉取请求

| 改动 | 最低本地门禁 |
| --- | --- |
| 文档、README、GitDiagram 刷新 | `--fast` |
| 仅测试 | `--fast`，然后 `mcpp test <pattern>` |
| `src/`、`platform/`、`build.mcpp`、脚本 | `--fast`、构建、完整测试、bench、tidy |
| 发布元数据 / 版本升级 | `--fast`、`--all`，然后打标签 |
| 包或工作流改动 | `--all`，并在可能时手动触发工作流 |

PR CI 运行 lint（`--fast`）、差异 clang-tidy、Linux+Windows 构建/测试/bench 矩阵，以及 Linux 包使用方检查；仅文档改动（`**.md`、`docs/**`、`LICENSE`、issue 模板）会跳过 CI，同一 ref 的新运行会取消上一次运行。Windows 作业不运行 lint、tidy 或打包步骤。tidy 失败时会在 `.tidy/logs/` 下输出各翻译单元日志。

规则：

- 保持每个 diff 聚焦；不要把版本升级与无关重构混在一起。
- 为行为改动添加回归测试；新测试使用 `tests/test_support.h`（`LUME_TEST`、`LUME_CHECK`、`LUME_CHECK_EQ`）。
- 源码、脚本、工作流和英文文档保持 **ASCII-only**，使用 LF 行尾且无尾随空白，并遵循 **Google C++ 风格**；推送前运行 **`./scripts/check.sh --fast`**。
- 不要在没有注释说明诊断有误、或该拼写是标准/库所要求的情况下添加 `NOLINT`。
- 行为或契约变化时更新 `docs/`。[架构](./architecture.md)是规范设计；README 中的 GitDiagram 是生成的概览。文档改动遵循[文档规范](./style.md)；面向用户的发布需更新发布说明或 `CHANGELOG.md` 及版本元数据。
- 提交主题使用祈使句式的 ASCII 英文，例如 `docs: tighten README and CONTRIBUTING`；提交范围应限于该 PR 的改动，并在 PR 中说明改了什么及为什么。
