---
layout: home
hero:
  name: Lume
  text: 模块化 C++23 UI 框架
  tagline: Key 复用、帧节拍引擎、逻辑 DIP 缩放，以及小而可预测的 API。
  actions:
    - theme: brand
      text: 阅读架构
      link: /zh/architecture
    - theme: alt
      text: 在 GitHub 查看
      link: https://github.com/weiwei201906/Lume
features:
  - title: 保留式、带 Key 的组件
    details: 重建时按不依赖 RTTI 的 TypeId 和 Key 复用子组件，保留 State、文本、焦点和动画；API 保持小而明确。
  - title: 可预测的帧
    details: 帧路径无互斥锁、单帧在途、文本 arena 有界，回放/提交超时可配置；异常要么计数，要么 fail closed。
  - title: 真实的多后端矩阵
    details: Linux OpenGL、Windows OpenGL、Windows Vulkan 和 Windows D3D12 以独立产物发布；Windows 支持逻辑 DIP 缩放。
---

## 从这里开始

- **[架构](/zh/architecture)** — 分层、所有权、帧流水线、输入、文本、DPI、限制与 CI/CD。
- **[组件与输入](/zh/widgets)** — `Widget`、`WidgetTree`、Key、状态、焦点、指针路由、`ScrollView`、`TextField` 与无障碍语义。
- **[协程](/zh/coroutines)** — UI 线程调度器与动画等待。
- **[打包](/zh/packaging)** — 包身份、发布产物与发布流水线。
- **[图形后端](/zh/backends)** — 支持的平台、payload 与排除项。

::: tip 选择正确的产物
**默认归档** `weiwei201906.lume-<version>.tar.gz` 是 mcpp-index 包，携带
**Linux OpenGL + Windows OpenGL** payload。单平台/单后端请选变体归档：
`-linux-x64-gl`、`-windows-x64-gl`、`-windows-x64-vulkan` 或
`-windows-x64-d3d12`。
:::

::: warning 实验性支持
**macOS arm64 OpenGL/CGL** 已在 CI 中构建并做无头测试，但不是发布 payload；
Metal 仍属实验性且不在 CI 中构建。**Linux Vulkan** 在当前 locked Tgfx 版本中
不可用。排除项记录在 `release-matrix.json` 中。
:::

## 当前版本

当前版本为 **v0.2.1**。查看[发布说明](/zh/release-notes/v0.2.1)和
[CHANGELOG](https://github.com/weiwei201906/Lume/blob/main/CHANGELOG.md)，或浏览
[全部发布](https://github.com/weiwei201906/Lume/releases)。

- 本地 **70 个测试通过**；完整 clang-tidy 覆盖**全部翻译单元**。
- **mcpp 2026.12.18.1**、GCC 16.2 和 `mcpplibs.os` 驱动构建。
- **CD** 发布默认归档、四个平台/后端变体、`release-matrix.json`、
  `weiwei201906.lume.lua` Form A descriptor 和校验和。

::: info 文档语言
本指南提供 **English** 和 **简体中文** 两个版本。
:::
