---
layout: home
hero:
  name: Lume
  text: A modular C++23 UI framework
  tagline: Keyed reconciliation, a frame-paced engine, logical-DIP DPI, and a small predictable API.
  actions:
    - theme: brand
      text: Read the architecture
      link: /architecture
    - theme: alt
      text: View on GitHub
      link: https://github.com/weiwei201906/Lume
features:
  - title: Retained, keyed widgets
    details: Rebuilds reuse matching children by RTTI-free TypeId and key, keeping State, text, focus, and animations. The API stays small and explicit.
  - title: Predictable frames
    details: No mutex on the frame path, one in-flight frame, bounded text arena, and a configurable replay/submit deadline. Failures are counted or fail closed.
  - title: Real backend matrix
    details: Linux OpenGL, Windows OpenGL, Windows Vulkan, and Windows D3D12 payloads ship as separate release artifacts; Windows DPI is logical-DIP aware.
---

## Start here

- **[Architecture](/architecture)** - layers, ownership, frame pipeline, input,
  text, DPI, limits, and CI/CD.
- **[Widgets and input](/widgets)** - `Widget`, `WidgetTree`, keys, state,
  focus, pointer routing, `ScrollView`, `TextField`, and accessibility semantics.
- **[Coroutines](/coroutines)** - the UI-thread scheduler and animation waits.
- **[Packaging](/packaging)** - package identity, release artifacts, and the
  release pipeline.
- **[Graphics backends](/backends)** - supported platforms, payloads, and
  exclusions.

::: tip Choose the right artifact
The **default archive** `weiwei201906.lume-<version>.tar.gz` is the
mcpp-index package and carries **Linux OpenGL + Windows OpenGL** payloads.
Pick a variant archive for one platform/backend:
`-linux-x64-gl`, `-windows-x64-gl`, `-windows-x64-vulkan`, or
`-windows-x64-d3d12`.
:::

::: warning Experimental surfaces
**macOS arm64 OpenGL/CGL** is built and headless-tested in CI but is not a
released payload, and Metal remains experimental/not CI. **Linux Vulkan** is
unavailable in the pinned Tgfx revision. These exclusions are recorded in
`release-matrix.json`.
:::

## Current release

The current release is **v0.2.1**. See the
[release notes](/release-notes/v0.2.1) and
[CHANGELOG](https://github.com/weiwei201906/Lume/blob/main/CHANGELOG.md), or
browse all [releases](https://github.com/weiwei201906/Lume/releases).

- **70 tests pass** locally; full clang-tidy covers **every translation unit**.
- **mcpp 2026.12.18.1**, GCC 16.2, and `mcpplibs.os` drive the build.
- **CD** publishes the default archive, four platform/backend variants,
  `release-matrix.json`, the `weiwei201906.lume.lua` Form A descriptor, and
  checksums.

::: info Languages
This guide is available in **English** and **[&#31616;&#20307;&#20013;&#25991;](/zh/)**.
:::
