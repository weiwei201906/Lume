# Lume 架构

本页是 Lume 在 **v0.2.1** 下关于分层、线程模型、所有权、帧流转与限制的**规范性契约**；违反其中任何不变量的代码即使能编译也是 bug。请先阅读分层与线程映射（第 3、5 节），再读帧流水线（第 7 节）；[组件与输入](./widgets.md) 说明 API 与行为，[协程](./coroutines.md) 说明协程模型，[图形后端](./backends.md) 说明平台支持，[打包](./packaging.md) 说明产物。延后事项（第 19 节）不属于本契约。版本变更见 [v0.2.1 发布说明](./release-notes/v0.2.1.md)，文档约定见[文档规范](./style.md)。

## 架构图 {#architecture-diagrams}

下方的**动态概览**由 GitDiagram 根据当前仓库生成，不会随每次推送自动重绘；结构变更后请在 GitDiagram 上点击 **Regenerate**，热链图片会原地更新。详细的 **Mermaid 流程图**由 `.github/workflows/gitdiagram.yml` 从 GitDiagram 的 Markdown 孪生版本刷新（**每日 04:23 UTC** 及手动触发）。

[![Lume 架构图](https://gitdiagram.com/weiwei201906/lume/diagram.png)](https://gitdiagram.com/weiwei201906/lume)

<!-- GITDIAGRAM:MERMA:START -->
```mermaid
flowchart TD

subgraph group_framework["UI framework"]
  node_config["Configuration<br/>[config.cpp]"]
  node_app["Application<br/>[app.cpp]"]
  node_widget_tree["Widget tree<br/>[widget.cpp]"]
  node_widgets["Widgets and state"]
  node_layout["Flex layout<br/>[layout.cpp]"]
  node_gestures["Gestures and input<br/>[gesture.cpp]"]
  node_paint["Paint recording<br/>[render.cppm]"]
end

subgraph group_runtime["Engine runtime"]
  node_engine["Engine state<br/>[state.cppm]"]
  node_render_thread["Render thread<br/>[render_thread.cpp]"]
  node_foundation["Queues and scheduler"]
end

subgraph group_text_motion["Text and animation"]
  node_animation["Animation<br/>[animation.cpp]"]
  node_font_metrics["Font metrics<br/>[font_metrics.cpp]"]
  node_font_size["Font size rules<br/>[font_size.h]"]
end

subgraph group_embedder["Native embedder"]
  node_native_window["Native window"]
  node_typeface_cache["Typeface cache<br/>[typeface_cache.h]"]
  node_blob_cache["Text blob cache<br/>[text_blob_cache.h]"]
  node_teardown["Window teardown"]
  node_platform_api["Platform interface<br/>[platform.h]"]
  node_platform_events["Raw input events<br/>[platform_events.h]"]
  node_linux_adapter["Linux adapter<br/>[linux.cpp]"]
  node_windows_adapter["Windows adapter<br/>[win32.cpp]"]
  node_mac_adapter["macOS adapter<br/>[macos.mm]"]
end

node_developer(("App developer"))
node_tgfx["Tgfx graphics"]

node_developer -->|"configures"| node_config
node_developer -->|"runs"| node_app
node_app -->|"uses"| node_config
node_app -->|"owns root"| node_widget_tree
node_widget_tree -->|"mounts"| node_widgets
node_widgets -->|"uses"| node_layout
node_widgets -->|"records paint"| node_paint
node_widget_tree -->|"routes input"| node_gestures
node_app -->|"starts"| node_engine
node_engine -->|"uses channels"| node_foundation
node_engine -->|"dispatches work"| node_render_thread
node_render_thread -->|"consumes commands"| node_paint
node_widgets -->|"measures text"| node_font_metrics
node_font_metrics -->|"validates sizes"| node_font_size
node_native_window -->|"validates sizes"| node_font_size
node_native_window -->|"resolves fonts"| node_typeface_cache
node_native_window -->|"caches text"| node_blob_cache
node_native_window -->|"creates and polls"| node_platform_api
node_native_window -->|"orders cleanup"| node_teardown
node_platform_api -->|"uses event types"| node_platform_events
node_linux_adapter -->|"implements"| node_platform_api
node_windows_adapter -->|"implements"| node_platform_api
node_mac_adapter -.->|"implements"| node_platform_api
node_native_window -->|"draws and presents"| node_tgfx
node_platform_api -->|"creates graphics window"| node_tgfx
node_widgets -->|"uses animations"| node_animation
node_animation -->|"schedules coroutines"| node_foundation

click node_config "https://github.com/weiwei201906/lume/blob/main/src/config/config.cpp"
click node_app "https://github.com/weiwei201906/lume/blob/main/src/app/app.cpp"
click node_widget_tree "https://github.com/weiwei201906/lume/blob/main/src/widget/widget.cpp"
click node_widgets "https://github.com/weiwei201906/lume/tree/main/src/widget"
click node_layout "https://github.com/weiwei201906/lume/blob/main/src/layout/layout.cpp"
click node_gestures "https://github.com/weiwei201906/lume/blob/main/src/gesture/gesture.cpp"
click node_paint "https://github.com/weiwei201906/lume/blob/main/src/render/render.cppm"
click node_engine "https://github.com/weiwei201906/lume/blob/main/src/engine/state.cppm"
click node_render_thread "https://github.com/weiwei201906/lume/blob/main/src/engine/render_thread.cpp"
click node_foundation "https://github.com/weiwei201906/lume/tree/main/src/foundation"
click node_animation "https://github.com/weiwei201906/lume/blob/main/src/animation/animation.cpp"
click node_font_metrics "https://github.com/weiwei201906/lume/blob/main/src/text/font_metrics.cpp"
click node_font_size "https://github.com/weiwei201906/lume/blob/main/src/text/font_size.h"
click node_native_window "https://github.com/weiwei201906/lume/blob/main/src/embedder/embedder_common.cpp"
click node_typeface_cache "https://github.com/weiwei201906/lume/blob/main/src/embedder/typeface_cache.h"
click node_blob_cache "https://github.com/weiwei201906/lume/blob/main/src/embedder/text_blob_cache.h"
click node_teardown "https://github.com/weiwei201906/lume/blob/main/src/embedder/native_window_teardown.h"
click node_platform_api "https://github.com/weiwei201906/lume/blob/main/platform/platform.h"
click node_platform_events "https://github.com/weiwei201906/lume/blob/main/platform/platform_events.h"
click node_linux_adapter "https://github.com/weiwei201906/lume/blob/main/platform/linux.cpp"
click node_windows_adapter "https://github.com/weiwei201906/lume/blob/main/platform/win32.cpp"
click node_mac_adapter "https://github.com/weiwei201906/lume/blob/main/platform/macos.mm"

classDef toneNeutral fill:#f8fafc,stroke:#334155,stroke-width:1.5px,color:#0f172a
classDef toneBlue fill:#dbeafe,stroke:#2563eb,stroke-width:1.5px,color:#172554
classDef toneAmber fill:#fef3c7,stroke:#d97706,stroke-width:1.5px,color:#78350f
classDef toneMint fill:#dcfce7,stroke:#16a34a,stroke-width:1.5px,color:#14532d
classDef toneRose fill:#ffe4e6,stroke:#e11d48,stroke-width:1.5px,color:#881337
classDef toneIndigo fill:#e0e7ff,stroke:#4f46e5,stroke-width:1.5px,color:#312e81
classDef toneTeal fill:#ccfbf1,stroke:#0f766e,stroke-width:1.5px,color:#134e4a
class node_config,node_app,node_widget_tree,node_widgets,node_layout,node_gestures,node_paint toneBlue
class node_engine,node_render_thread,node_foundation toneAmber
class node_animation,node_font_metrics,node_font_size toneMint
class node_native_window,node_typeface_cache,node_blob_cache,node_teardown,node_platform_api,node_platform_events,node_linux_adapter,node_windows_adapter,node_mac_adapter toneRose
class node_developer,node_tgfx toneIndigo
```
<!-- GITDIAGRAM:MERMA:END -->

::: tip 流程图由脚本维护
标记之间的 Mermaid 块由 `scripts/refresh-gitdiagram.py` 生成，**请勿手动编辑**。在 GitDiagram 上点击 **Regenerate** 后，运行该脚本或手动触发工作流即可刷新本页；两图只是概览，规范性细节以本页和源码为准。
:::

## 1. 目标与约束 {#1-goals-and-constraints}

Lume 是一个 C++23 UI 框架，以单个 mcpp 库的形式构建在 **Tgfx**（唯一的 GPU 抽象）、**Taitank**（flexbox）、FreeType（CPU 文本度量）和 C++ 协程（动画与高层交互）之上。

- 采用 C++23 模块、单个 mcpp 包，不提供 header-only API；遵循 Google 风格，clang-tidy 零告警，不使用裸 `new`/`delete`；源码、脚本、文档和提交保持纯 ASCII（`docs/zh/` 下的中文译文除外）。
- **只有两个应用可见线程**（UI 与渲染）。**只有渲染线程访问 Tgfx**；只有 UI 线程访问组件树、Taitank 或动画状态。两者通过**有界 SPSC 通道**加信号量连接；帧路径上不使用互斥锁。
- **最多一帧在途**；错过展示是致命错误，帧路径上的任何队列或分配都不得无界增长。

## 2. 设计原则 {#2-design-principles}

1. **每个可变域只有一个写者。** 每个可变对象只有一个拥有线程；跨线程数据必须被复制、移动或保持不可变。
2. **有界交接。** 队列容量固定；背压时丢弃帧或按 fail closed 处理。
3. **帧按阶段排序。** 依次执行输入、tick、协程恢复、构建、采样、布局、绘制、提交与等待；构建先于场景采样，因此 `SetState` 立即可见。
4. **分配有度量。** 稳态是未变树路径：空闲布局加上绘制到复用的 `Frame`；脏 Taitank 重布局会被跟踪，但不承诺零分配。
5. **Fail closed。** 帧复用、无效配置、预算溢出、控制事件溢出或错过展示，都会被报告或拒绝，绝不静默破坏状态。

## 3. 分层映射 {#3-layer-map}

| **层** | **拥有** | **生命周期与线程** |
| --- | --- | --- |
| 应用代码 | 组件、`State` 对象、路由、用户协程 | 归应用所有；在 UI 线程上驱动 |
| 框架（`lume.widget`、`lume.animation`、`lume.gesture`） | `Widget`/`WidgetTree`、构建层、Taitank 节点、焦点/捕获/悬停、绘制录制、语义 | UI 线程；状态随根及其 `WidgetTree` 存续 |
| 引擎（`lume.engine`、`lume.foundation`） | 状态机、`RenderThread`、`CoroutineScheduler`、通道、信号量、在途 `Frame` | UI 生产帧/事件；渲染线程消费并拥有状态机 |
| 嵌入器（`lume.embedder`、`platform/`） | 原生窗口、Tgfx 对象、输入泵、回放/展示、DPI、文本缓存 | 渲染线程；macOS 窗口/表面钩子运行在主线程；在渲染线程退出前关闭 |
| OS / GPU | 原生窗口系统、驱动、展示 | Lume 之外；仅通过嵌入器和 Tgfx 访问 |

组件层从不导入嵌入器或引擎；`lume.engine.render` 拥有窗口与回放循环，`lume.app` 导入嵌入器仅用于泵送主线程。渲染 API 是**扁平的**：组件把命令录制到 `Frame`，由嵌入器回放；不存在渲染器层级、`Element` 或 `RenderObject`。

## 4. 模块与依赖 {#4-modules-and-dependencies}

依赖方向向下：`lume.core` 不导入任何 Lume 模块；`lume.render` 与 `lume.embedder` 从不导入 `lume.widget`；`lume.widget` 只导入 `lume.core`、`lume.layout`、`lume.render` 和 `lume.text`。根模块再导出十二个模块：`lume.core`、`lume.config`、`lume.foundation`、`lume.render`、`lume.layout`、`lume.text`、`lume.widget.defaults`、`lume.animation`、`lume.gesture`、`lume.engine`、`lume.embedder` 和 `lume.app`；`lume.widget.defaults` 再导出并注册具体组件。

## 5. 线程模型 {#5-threading-model}

- **UI 线程**拥有组件树、`WidgetTree`、Taitank 节点、动画、协程调度器与 `Frame` 编码。
- **渲染线程**拥有原生窗口、Tgfx device/context/surface、文本缓存、回放与事件泵；在 macOS 上，窗口/表面创建经 `PlatformWindow::RunOnWindowThread` 在主线程执行，而提交与回放仍在渲染线程。

规则：

- `Application::Run` 阻塞调用者并将其变为 UI 线程；它**不可重入**（第二次调用返回 1）。`RenderThread::Start` 创建线程，`Stop` 设置停止标志并释放信号量，`Wait` 等待线程结束；**`Wait` 无界**（第 7.2 节）。
- **UI 线程绝不调用 Tgfx；渲染线程绝不调用任何组件函数。** 不使用 GLFW：嵌入器创建平台窗口，并把原生句柄交给 Tgfx（WGL、EGL、CGL/Metal）。
- 指针/按键消息变为 `EngineEvent` 值，由 `WidgetTree` 路由（第 6.3 节）；resize/DPI 变化变为 `EngineEventType::kResize` 并触发布局重算（第 11 节）。
- 配置由 `mcpplibs.cmdline` 一次性解析为不可变的 `Config`；启动后没有任何层再读取 argv。直接构造的配置用 `ValidateConfig` 校验。
- UI 线程提交一帧，然后等待回放完成，保持**最多一帧在途**。
- 共享状态仅限小型原子量：发布的 `EngineState`（仅作提示）、`running`/`stop` 标志、事件溢出状态和丢弃计数器；事件与帧携带负载。**稳态帧路径上不使用 `std::mutex`**；启动、关闭、字体加载和测试中允许使用互斥锁。

::: warning 线程归属
**UI 线程绝不调用 Tgfx；渲染线程绝不调用任何组件函数。** 不要从其他线程调用 `WidgetTree` 的公共方法：这类调用会被拒绝并计入 `ThreadViolations()`，且不会改变状态。稳态帧路径上也不得引入 `std::mutex`。
:::

### 原生销毁顺序 {#native-teardown-order}

Tgfx 对象持有指向原生窗口的句柄，因此 `NativeWindow::Close` 按以下顺序释放：**canvas、surface、text blobs、typefaces、context、device、Tgfx window，最后是 platform window/display**（`src/embedder/native_window_teardown.h`）。渲染线程在每次退出时都通过显式关闭加 `WindowCloser` 守卫关闭窗口；`Close` 是幂等的。在 macOS 上，销毁会转交主线程执行，同时 `Application` 与 `RenderThread::Wait` 仍泵送平台队列。

## 6. 所有权与生命周期 {#6-ownership-and-lifetime}

### 6.1 组件树 {#61-widget-tree}

- **子节点是强引用，父链接是弱引用**（`Parent()` 锁定弱边；`ParentRaw()` 为无锁遍历）。**每个 `Widget` 拥有一个 `LayoutNode`**；Taitank 节点持有裸父/子链接，在树存活期间有效，不存在单独的 `LayoutTree` 所有者。
- `AddChild` 忽略 null 和自身，拒绝祖先、重复 key 的兄弟（在变更前抛出异常）以及同一父节点下的重复子节点；重新挂接时先校验布局插入。`LayoutNode::InsertChild` 拒绝 null、自身、重复项、越界索引（`[0, ChildCount()]`）、已测量父节点（`Text` 及其他被测量节点是叶子）和祖先环；被拒绝的插入不会改动两棵树。
- **子节点可以比父节点活得更久**：父析构函数从布局节点移除每个子节点，并清空其 `parent_`、`parent_raw_` 和 `tree_`。`AdoptChildren`/`AdoptTree` 在挂载或首次布局时修复构造函数建立的弱链接；在此之前，`Parent()` 以 `Mount` 为准。
- **一个组件至多属于一个 `WidgetTree`**；重新挂接已挂载的组件会将其从旧树分离，并清除两棵树中过期的焦点、捕获和悬停。

### 6.2 WidgetTree、构建层与 State {#62-widgettree-build-layer-and-state}

`WidgetTree` 拥有根 `shared_ptr`、焦点、点击目标、逐指针捕获、悬停组件、脏构建队列、绘制 `Generation()` 和所有者线程；`Application` 为传给 `Run` 的根拥有一个 `WidgetTree`。**其他线程调用公共树方法会被拒绝并计入 `ThreadViolations()`，且不会改变状态。** `Generation()` 按树独立；`GlobalSceneGeneration()`/`MarkPaintDirty()` 仍是循环读取的线程局部兼容纪元，旧的静态焦点/点击辅助函数只能看到调用线程的树以及一个线程局部分离槽位。`BuildableWidget` 构建单个子节点或子节点列表（`BuildWidget`/`Build`、`BuildWidgets`/`BuildChildren`）。

- **构建调度：** `MarkNeedsBuild`/`SetState` 以每个组件 O(1) 的标记加入脏双端队列；`Build()` 运行一轮，并把构建期间的 `SetState` 延后到下一轮。**每轮最多 1024 次构建**；其余组件继续留在队列中。
- **组件就是被保留的元素。** `ReconcileChildren` 按 `Widget::TypeId()` + `Key`（字符串或带符号 64 位整数；`SetKey`/`Key::FromIndex`/`Options::WithKey`）匹配重建的子节点：类型和 key 相同则复用保留的组件，通过 `UpdateFrom()` 与 `OnUpdate()` 刷新并协调其子节点。`TypeId()` 返回每类型静态标签的地址（`Widget::TypeTag<T>()`），`IsBuildable()` 取代 `dynamic_cast`；协调与组件层都不依赖 RTTI。带 key 的子节点可以重排而无需卸载；不带 key 的子节点先按位置匹配，再匹配第一个未匹配的同 `TypeId()` 无 key 兄弟；被移除的子节点卸载，新子节点挂载。
- **回调由保留对象采纳，绝不从临时壳复制。** `UpdateFrom()` 只复制非回调配置；随后在保留组件上运行 `OnUpdate()`：默认实现刷新由 `Options` 提供的声明式 `on_click`（省略时清除），而直接通过 `SetOnClick`、构造函数或 `OnMount` 安装的回调始终属于该存活实例。派生组件重写 `OnUpdate()` 来重绑自己的 `this` 回调，并与 `OnMount()` 配对完成首次安装。因此重建父组件不会留下指向已销毁壳的回调。
- **无效子节点会被诊断，而不是静默丢弃。** null、自身、祖先、外来父节点、重复项、跨域 key 条目，以及匹配到的 `BuildableWidget` 壳上附带的子节点（它通过 `Build()` 拥有子节点），都会计入 `Widget::InvalidChildAttempts()`/`InvalidChildWarnings()` 并镜像到 `WidgetTree`。首次拒绝记录一条 WARNING，之后每 `Widget::kInvalidChildWarningInterval`（**64**）条拒绝才再警告一次。调试构建抛出 `std::invalid_argument`；release 构建记录诊断并只丢弃违规项。普通容器壳的构造函数子节点仍会被采纳并协调。
- **构建错误在树边界 fail closed。** `WidgetTree::Mount()`/`Build()` 在调试构建中重新抛出（`BuildErrorsPropagate()` 为真）；release 构建捕获并把首个诊断锁存到 `BuildError()`/`BuildErrors()`，记录 ERROR，停止该轮并把组件留在队列中，通过 `BuildFailed()` 报告。`PaintErrorBar()` 绘制诊断条；`Application::Run` 用它代替损坏的树、停止循环并返回非零。之后成功的完整一轮（或 `Unmount()`）清除锁存，累计计数保留。重复兄弟 key 仍在变更前抛出，组件可重试。
- `BuildableWidget` 拥有它构建的子节点（常规 `children_` 项）；`SetBuiltChild`/`SetBuiltChildren` 执行协调，并忽略无效或外来的项。重建后的 `TextField` 保留其文本/光标，除非新配置请求了不同的初始文本；子 State、焦点和动画都会保留。
- `StatefulWidget` 拥有 `std::unique_ptr<StateBase>`：挂载时依次运行 `CreateState`、`InitState` 与首次构建。除非已挂载、已归树所有且已附加，否则 `StateBase::SetState` 是空操作；卸载会销毁 State，重新附加会创建新的 State。
- **增量边界刷新：** 脏布局后，`UpdateBounds` 访问脏路径（dirty spine）以及绝对边界发生变化的子节点，**跳过干净子树**；`LastLayoutStats()` 报告 `visited`/`skipped_subtrees`。Taitank 的缓存 `LayoutImpl` 重算脏路径，Lume 的选择性像素转换跳过干净且未移动的子树，不再调用整树 `ConvertLayoutResult()`；`LayoutNode::LastLayoutStats()` 报告 `recomputed`/`converted`/`skipped_subtrees`（第 11 节）。

### 6.3 输入路由、文本编辑与语义 {#63-input-routing-text-editing-and-semantics}

- `PointerEvent::pointer_id` 标识指针；**0 是鼠标，适配器目前只发出 0**。捕获与点击目标按 id 区分（`PointerCapture(id)`、`ClickTarget(id)`）；无参形式是鼠标视图。
- **按下（Down）** 对根做命中测试，捕获命中目标，选择最近的带点击回调的祖先，并冒泡直到被处理。**移动/抬起（Move/up）** 沿一条由 `shared_ptr` 固定的链发送到该指针的捕获目标。新的按下只取消该指针的手势。
- 抬起时，该指针的点击目标和捕获先被清除，然后沿链运行 `OnPointerCancel(const PointerEvent&)`。带指针信息的钩子会转发到旧版 `OnPointerCancel()`，除非组件正在跟踪另一个指针；移除或隐藏子树会中止其手势。
- **悬停（Hover）** 只适用于未被捕获的鼠标（id 0）移动：旧目标收到 `OnHoverEvent(false)`，新目标收到 `OnHoverEvent(true)`。只有绘制输出变化时，移动才请求一帧；按下、抬起、按键和 resize 总是请求（第 7.1 节）。隐藏、分离、销毁或卸载悬停子树会清除悬停状态。
- 按键事件**只发送给树中拥有焦点的组件**；`RequestFocus` 只接受已挂载且可聚焦的组件，`SetFocusable(false)` 会释放焦点。隐藏或移除子树会清除焦点、点击目标、捕获和悬停；隐藏的 State 保持挂载，分离则销毁它。
- `TextField` 是单行的：支持 UTF-8 码点选择（`Shift+arrow`、Ctrl+A、鼠标拖动）、替换/删除，以及跟随光标的水平滚动 `ScrollOffset()`。IME 预编辑使用 `SetPreedit`/`CommitPreedit`/`ClearPreedit` 和 `KeyEvent` 的 `kPreedit`/`kCommit`；**Win32 映射 `WM_IME_COMPOSITION`/`WM_IME_ENDCOMPOSITION`**。提交前预编辑不改变 `Text()`；提交会替换选区、触发一次 `on_changed` 并清除预编辑。
- **语义是纯拉取式快照。** `SemanticRole`、`SemanticAction`、`SemanticFlag`、`SemanticNode` 与 `WidgetTree::Semantics()` 暴露已挂载可见树的扁平前序快照（role、label、value、hint、bounds、actions、flags、identity、子索引）。它从不影响布局、命中测试或绘制；**未接入任何 OS 读屏桥接或动作分发**（第 19 节）。各组件的确切行为见[组件与输入](./widgets.md)。

### 6.4 回调与资源生命周期 {#64-callback-and-resource-lifetime}

- **回调先做快照，并在调用前固定接收者。** `weak_from_this().lock()` 保持组件存活；`on_click` 与 `AnimationController::on_update_` 被复制到局部变量，因此回调可以替换自身、移除组件或丢弃最后一个外部引用，而不会使本次调用失效。回调返回后不再触碰任何成员。
- `TextField::on_changed`/`on_submit` 得到的是编辑前文本自有快照的视图（在其中调用 `SetText` 不会使其失效），仅在该次调用期间有效。`DispatchPointer` 固定祖先链，`DispatchKey` 固定焦点组件；路由状态在取消钩子之前清除，回调之后不再触碰树成员。
- `Widget` 析构函数会通知所属树；分离、隐藏和销毁都会清除路由状态。录制时，文本与字体路径被复制进帧 arena，因此渲染线程从不依赖组件字符串的生命周期；在途守卫（第 7.3 节）保护 arena 直到回放结束。

## 7. 帧流水线 {#7-frame-pipeline}

一帧先在 UI 线程上按阶段有序执行，再在渲染线程上回放与发布；7.1 与 7.2 节是规范性的。

### 7.1 UI 线程 {#71-ui-thread}

1. **排空事件**直到为空。Resize 更新逻辑视口、`dpi_scale_`、根尺寸并重新布局；按下/抬起、按键和 resize 会请求一帧。**连续移动按指针 id 合并**，并在按下/抬起/按键/resize 之前刷新；只有事件被处理或场景代数推进时，移动才请求一帧。`kError` 会被记录并停止循环（退出码 1）；`kStopped` 停止循环。
2. **推进动画 tick：** `AnimationScheduler::Tick(delta)` 推进运行中的控制器，并报告是否有控制器前进。
3. **恢复协程：** 先 `CoroutineScheduler::BeginFrame(timestamp)`，再 `RunReady(256)`。协程可以把组件标记为脏或调用 `SetState`，但不得构建、布局、绘制或访问 Tgfx。
4. **构建：** `WidgetTree::Build()` 在场景采样前运行一轮（最多 1024 次构建），因此本轮 tick 产生的 `SetState` 会立即对绘制决策可见。
5. **采样并决策：** 首帧、被请求的帧（输入、resize、显式请求）、动画推进、协程恢复或场景代数变化时，`FrameGovernor::ShouldPaint` 为真；否则循环记录一次跳过帧，并等待下一个截止时间。
6. **布局：** `root->Layout(viewport_width, viewport_height)`；树干净且视口未变时，O(1) 快速路径直接返回。
7. **绘制：** 执行 `frame->BeginPass(config.command_budget)`，然后创建 `PaintContext` 并调用 `root->PaintTree(context)`。文本与字体路径进入帧的**按需增长文本 arena**：从 **4 KiB** 起步，按几何级数增长到 `Frame::text_arena_limit`（默认 `Frame::kTextArenaCap`，**16 MiB**），每次增长都会复制已用前缀并修复先前的视图。`DrawText` 把 `font_path` + 文本作为一个整体接纳：若 arena 上限或命令预算拒绝，则不复制任何内容，整段文本被完整丢弃，`dropped_text_bytes` 计入全部文本 + `font_path` 字节，预算拒绝还会递增 `dropped_commands`。`DropWarningLimiter` 记录**首个丢弃帧，之后每 60 个丢弃帧最多一条警告**；循环把丢弃汇总到 `Application::DroppedCommands()`/`DroppedTextBytes()`/`DropWarnings()`。
8. **提交：** 先 `frame->MarkInFlight()`，再 `RenderThread::Submit(frame)`。若命令环已满或引擎正在停止，循环调用 `MarkPresented()`、泵送主线程、让出时间片，并在下一个 tick 重试，**不分配新帧**。
9. **等待：** 等待渲染线程完成帧 N 的回放/提交并归还所有权。这是**回放/GPU 提交屏障，不是显示/vsync 栅栏**。以 **8 ms** 为片轮询 `WaitFrame`，片间泵送平台主循环。截止时间为 `Config::replay_timeout_ms`（**默认 5000 ms；0 = 不设截止时间**；最大 600000；旧的 `present_timeout_ms` / `--present_timeout_ms` 拼写已移除，CLI 会将其视为未知选项）。若渲染线程停止，则退出循环；若其仍存活而截止时间已到，记录它是否已开始该帧（`HasStartedFrame`：回放/驱动停滞）或从未开始（队列/线程停滞），随后停止循环、设置**退出码 1**、把原因写入 `Application::LastError()`，并让该帧保持在途；它绝不会被替换或再次入队。

启动时，`Run` 校验配置与根，创建渲染线程，加载字体，挂载并构建根一次，按初始逻辑视口设定尺寸并布局；循环的首帧被强制绘制。

::: tip 帧预算与丢弃
`command_budget` 是**单帧录制上限，不是队列容量**（默认 **16384**）；文本 arena 上限为 **16 MiB**。超限不会破坏帧状态：命令被整条丢弃并计数，通过 `DroppedCommands()`/`DroppedTextBytes()` 和限频警告暴露。调整预算后，仍须满足回放截止时间与稳态零分配。
:::

### 7.2 渲染线程 {#72-render-thread}

1. **轮询：** 泵送原生消息循环，把连续的相邻指针移动折叠到最新位置，并发布指针/按键事件和 resize 变化。
2. **获取：** 弹出一个已提交的 `Frame`；若没有就绪帧，在 `frame_submitted` 上最多等待 **16 ms**，以保持原生消息与 resize 的响应性。
3. **回放：** 调用普通函数 `RenderFrame(window, frame)`：开始帧、回放每条命令，然后由 `EndFrame` 刷新/提交并返回 `BackendStatus`。这不是协程任务。非空客户区上的 `BeginFrame` 失败是 `kReplayFailed` 状态（零面积客户区是跳过帧）；`EndFrame` 失败可能是 `kNotReady`、`kReplayFailed`（没有录制到 GPU 工作）或 `kSubmitFailed`（后端拒绝提交）。
4. **发布：** 成功后先调用 `MarkPresented()`，再释放 `frame_presented` 并发布携带帧号的仅作提示 `FramePresented` 事件，这样 UI 线程下一次 `BeginPass` 不会与在途标记竞争。后端失败时，渲染线程递增 `FramesFailed()` 而绝不递增 `FramesCompleted()`，发布带帧号与后端消息的 `kError`，使引擎故障并停止；失败帧保持在途，绝不会被当作已展示而归还。

完成意味着回放与 `EndFrame` 的 GPU 提交都已完成；`EndFrame` 刷新并提交，**不等待屏幕展示**。`WaitFrame` 比较已提交/已完成计数器，因此已完成的帧可以返回 true，而停止/故障引起的释放从不会计入完成计数。**`RenderThread::Wait()` 无界**：没有超时、取消或进程内逃逸。`Stop()` 只设置停止标志并释放信号量；它无法中断阻塞在原生窗口或驱动调用（挂起的 swap、fence、GPU 提交）中的线程。若该线程永不返回，`Wait()`（以及 join、析构函数和 `Application::Run` 的清理）会无限阻塞；卡死的驱动需要终止进程或外部看门狗。

退出时，若引擎仍在运行，渲染线程应用 `kStop`，排空已排队帧但不展示，关闭窗口（第 5 节），应用 `kFinish`，记录被丢弃的可丢弃事件，清除 `Running()`，并发布 `kStopped`。

### 7.3 帧存储与在途守卫 {#73-frame-storage-and-the-in-flight-guard}

UI 线程拥有**一个 `Frame`**，并在展示后复用它；由于最多只有一帧在途，稳态帧路径在预热后既不分配命令存储，也不分配文本 arena。

- `BeginPass` 清除命令/文本状态，预留命令下限，并把 arena 增长到此前的高水位；`PaintContext` 调用 `PrepareArena()`。`Frame::kTextArenaCap` 为 **16 MiB**；`Frame::kCommandBudgetDefault` 等于 `Config::kDefaultCommandBudget`（**16384**）。
- **`frame->in_flight` 是所有权标记。** `MarkInFlight` 断言帧可复用；渲染线程在回放结束后调用 `MarkPresented`。`BeginPass` 与 `PaintContext` 拒绝在途帧并计入 **`reuse_violations`**；调试构建还会断言。
- `RenderCommand::text` 与 `font_path` 视图指向帧的 `text_arena`；帧在回放期间拥有这些字节，`MarkInFlight` 保护它们直到 `MarkPresented`。
- 没有帧槽或流水线：环携带 `std::shared_ptr<Frame>`，UI 只保留一个未完成帧。**回放超时是致命的**，不是延迟重试。

::: warning 在途帧与回放超时
**`frame->in_flight` 是所有权标记。** 在 `MarkPresented` 之前不要复用帧，也不要对在途帧调用 `BeginPass`/`PaintContext`。回放超时以退出码 1 结束，在途帧保持不动且绝不分配替代帧；`RenderThread::Wait()` 没有超时或取消，卡死的驱动只能靠终止进程或外部看门狗。
:::

## 8. 引擎状态机 {#8-engine-state-machine}

`EngineState` 由渲染线程拥有，并以原子方式发布。

| **状态** | **接受** | **拒绝** |
| --- | --- | --- |
| `Created` | `Start`（转 `Initializing`）、`Stop`（转 `Stopped`） | 其他一切 |
| `Initializing` | `Stop`、`SurfaceReady`（转 `Running`）、`Fault`（转 `Failed`） | 其他一切 |
| `Running` | `Frame`、`Resize`、`Suspend`（转 `Suspended`）、`Stop`、`Fault` | `Start` 及其他命令 |
| `Suspended` | `Resume`（转 `Running`）、`Resize`、`Stop` | 其他一切，包括 `Frame` |
| `Stopping` | `Finish`（转 `Stopped`） | 其他一切 |
| `Stopped` | 无（终态） | 一切 |
| `Failed` | `Stop`（转 `Stopped`） | 其他一切，包括 `Frame` 和 `Resize` |

被拒绝的命令会连同命令与状态一起记录，release 构建中绝不触发断言。帧提交在 `RenderThread::Submit` 中检查 `Running`。`BeginShutdown` 从 `Created`、`Initializing`、`Running`、`Suspended` 发送 `kStop`（`Created` → `Stopped`，其余 → `Stopping`）；`FinishShutdown` 从 `Stopping` 发送 `kFinish`。`BeginShutdown` 不改变 `Stopped`/`Failed`；在 `Failed` 上显式发送 `kStop` 会进入 `Stopped`。

### 信号量协议 {#semaphore-protocol}

两个帧信号量不携带负载，也不能单独保证顺序：**`frame_submitted`** 在压入帧后释放，在环为空时获取（**16 ms 超时**）；**`frame_presented`** 在回放与 `MarkPresented` 之后释放，UI 线程在轮询 `WaitFrame` 时以 **8 ms** 为片等待它。释放是**提示，不是计数事件**：消费者每次唤醒后都会重新读取队列与计数器，因此额外释放最多造成一次额外迭代。

### 关闭流程 {#shutdown}

1. UI 循环停止提交，卸载 `WidgetTree`（取消手势并清除焦点、点击目标、捕获、悬停），调用 `RenderThread::Stop()`，并在泵送平台主循环的同时等待。
2. 渲染线程停止，丢弃已排队帧但不展示，按第 5 节顺序关闭窗口，并发布 `kStopped`。
3. UI 线程 join，排空剩余的终态事件（包括最后的 `kError` 或 `kStopped`），并计算退出码。队列和帧只在 join 之后销毁；一帧绝不会同时被两个线程访问。

`Application::Run` 在重入调用、无效配置、空根、窗口创建失败、组件挂载/构建错误、边界异常、致命的回放超时或引擎 `kError`（包括后端回放/提交失败）时返回**非零退出码（1）**；`Application::LastError()` 保存上一次运行的首个致命诊断。可丢弃事件丢失（移动与帧通知）会记录为警告，本身不会导致运行失败。

## 9. SPSC 队列与背压 {#9-spsc-queues-and-backpressure}

`SpscRingQueue<T>` 是**运行时可指定容量**的无锁单生产者/单消费者环。

- 容量**向上取整为 2 的幂**（最小 2）；回绕通过掩码完成。头/尾是单调递增计数器，因此满队列也能用满每个槽位；生产者与消费者把对端索引缓存在各自独立的缓存行上。
- `TryPush`、`TryEmplace` 与 `TryPop` 是帧路径上仅有的操作；它们从不分配或阻塞，并**根据元素的拷贝/移动/构造是否可能抛出而条件性地 `noexcept`**：会抛出的元素将异常向外传播，槽位保持未构造或未改动，索引不前进；不抛异常的类型保持 `noexcept`。每个方向各有自己的队列。

| **通道** | **方向** | **容量与失败行为** |
| --- | --- | --- |
| 命令环 | UI 到渲染 | `shared_ptr<Frame>`；`Config::command_capacity`，默认 **64**（`render_queue_capacity`）。满时：`Submit` 返回 false；UI 重试同一帧。 |
| 控制事件 | 渲染到 UI | 按下/抬起、按键、resize、error、stopped；`Config::event_capacity`，默认 **256**（`event_queue_capacity`，最小 16）。满时：`Push` 返回 false，引擎转入 `Failed`；已排队事件排空后，`Pop` 产出一条合成的 `kError`（`engine control event queue overflow`）。 |
| 可丢弃事件 | 渲染到 UI | 移动与 `FramePresented`；固定容量 **32**。满时：新到事件被丢弃并计入 `DroppedEvents()`；绝不挤占控制事件。 |

两个事件环共享一个**全局序号**，因此消费者先产出序号较小的那个，较晚的移动无法越过较早的控制事件。移动与帧通知只是提示性的；`frame_presented` 信号量才是权威，`Application::Run` 在退出时记录丢弃计数。`Config::command_budget`（默认 **16384**，`command_budget`，最小 64）是**单帧录制上限，不是队列容量**；arena/丢弃统计见第 7.1 节。

## 10. 渲染命令流 {#10-render-command-stream}

命令是固定大小的记录。可变文本存放在帧的文本 arena 中，由 `std::string_view` 引用；帧在回放期间拥有这些字节。当前命令集：**`Rect`、`RRect`、`Text`、`Save`、`Restore`、`ClipRect`**。只存在已实现的用例：没有 transform、opacity、image、path 或 line 命令，也没有不支持命令的跳过计数器。

- `PaintContext` 拥有录制预算与绘制边界；`DrawRect`、`DrawRRect`、`DrawText`、`Save`、`Restore` 与 `ClipRect` 追加已初始化的命令；超过上限的命令被丢弃并计数。
- **文本在录制前复制进帧 arena**；arena 或预算拒绝会原子地丢弃该命令，并计入全部文本 + `font_path` 字节。**不透明度被烘焙进颜色的 alpha 通道**；`PaintContext::Visible` 会剔除完全位于视口外的矩形。
- **裁剪是可选且仅影响绘制**（`SetClipToBounds(true)`）；`Button` 默认启用。被裁剪组件用 `Save` / `ClipRect(Bounds())` / `Restore` 包住自身绘制与后代；嵌套裁剪取交集，完全被裁剪的后代不录制任何命令。回放时 `ClipRect` 与后端裁剪栈取交集。
- `HitTestSelf()` 让组件可以选择不作为命中目标，同时保持子节点可命中；`Button` 返回 `HasOnClick()`，因此没有回调的按钮处于禁用状态，并在命中测试中透明。裁剪从不影响布局或命中测试。
- `Save`/`Restore`/`ClipRect` 在嵌入器中按顺序回放，嵌入器从不重新计算布局或回调框架。`EndFrame` 用 `restoreToCount` 恢复，丢弃不平衡的 `Save`。命令扩展被延后（第 19 节）。

## 11. 布局 {#11-layout}

Taitank 由 `lume.layout` 封装；导出的 Lume 模块中不出现任何 Taitank 类型。

- **每个 `Widget` 拥有一个 `LayoutNode`**，即 `Widget::Layout` 使用的 Taitank 根；不存在单独的布局树所有者。
- **样式按差异更新。** `Widget` 缓存上一次的 Taitank 值，因此重复设置相等的值是空操作。`MarkNeedsLayout` 弄脏 Taitank 节点、设置布局标志、推进场景代数，并沿裸父链传播到根。
- `Widget::Layout(width, height)` 调用 `AdoptChildren`（带缓存），树干净且视口未变时立即返回（**O(1) 快速路径**，不分配），否则从根运行 Taitank。首次布局或根约束变化会强制完整边界刷新；原地脏变更使用增量 `UpdateBounds`（第 6.2 节）。`Widget::LastLayoutStats()` 报告 `visited`/`skipped_subtrees`。
- **增量 Taitank 布局与选择性转换。** 包装节点（`LumeTaitankNode`）运行 Taitank 带缓存的 `LayoutImpl`（只重算脏路径并复用干净兄弟），然后只把到达的子树转换到像素网格，而不是调用整树 `ConvertLayoutResult()`。干净且未移动的子树作为一个单元跳过；重算过的节点、转换后几何变化的节点或取整原点移动的节点继续向下。`LayoutNode::LastLayoutStats()` 报告最近一次 `Layout()` 的 `LayoutStats{recomputed, converted, skipped_subtrees}`。根尺寸变化会重算所有约束变化的节点。Taitank 自己的对齐流程仍可能改写重算容器的直接子节点缓存位置，因此这些子节点即使自身几何不变也会被转换；判断局部变更是否独立于无关子树大小，依据的是干净子树跳过。
- **`Overflow::kScroll`** 把布局节点标记为滚动容器：Taitank 测量子节点时去掉父级主轴高度约束（列方向下每个子节点保持自然高度），而容器保持自己的确定视口高度。`ScrollView` 使用它，裁剪到自身边界，并通过 `Widget::ChildContentOffset()` 把 `-ScrollOffset()` 应用到子节点；`UpdateBounds`、绘制、语义与命中测试读取的是同一组平移后的绝对边界。`BeforeChildrenLayout()` 在新的内容/视口高度已知后钳制偏移。
- **文本内容与字号会进入测量函数，并在 `Text` 上标记布局为脏。** `Button` 与 `TextField` 在固定布局高度上绘制标签，因此字号变化只使绘制失效（`TextField` 还会重置其光标宽度缓存）。测量回调使用 `FontMetrics`；缺失或无效字体会回退到确定性度量；字号在转换前校验（第 13 节）。
- 布局写入绝对 `Bounds` 矩形，供绘制和命中测试读取。未变树路径（空闲 `Layout`、向复用的 `Frame` 执行 `PaintTree`）不分配；脏重布局可能在 Taitank 内部为 flex 行分配，这部分单独跟踪（第 17 节）。

### 坐标单位与 DPI {#coordinate-units-and-dpi}

组件几何、布局、派发的指针坐标、绘制记录与字号使用**逻辑 DIP**（96 DPI 单位）；没有组件或布局代码施加隐式 DPI 缩放；嵌入器在窗口边界转换。

- `Config::window_width/window_height` 是逻辑 DIP。请求 1280x720 时按 1280x720 逻辑单位布局，并打开物理客户区 **`round(1280 * DpiScale())` x `round(720 * DpiScale())`**（150% 时为 1920x1080，200% 时为 2560x1440）。
- `PlatformWindow`（私有适配器）的 `Create(width, height, title)` 接受逻辑 DIP，通过 `Width()/Height()` 报告物理客户区大小，并暴露 `DpiScale()` = 每逻辑 DIP 的物理像素数。**不做 DPI 缩放的适配器返回 1.0**，因此 Linux/X11 与当前 macOS 适配器以物理像素运行。
- 在 Windows 上，适配器启用**每显示器 DPI 感知 v2**，以 `GetDpiForWindow()/96` 计算缩放，用 `AdjustWindowRectExForDpi` 设定尺寸，并处理 `WM_DPICHANGED`（更新缩放、用 `SetWindowPos` 采用 OS 建议的外框矩形、重新布局并重绘）。
- `NativeWindow` 负责转换：`Create` 接受逻辑 DIP；`Width()`/`Height()` 是物理像素；`PollEvents` 把原始物理指针坐标转换为逻辑 DIP。`BeginFrame` 清空物理表面并施加**一次 `DpiScale()` 的画布缩放**；`Draw*`、`ClipRect` 和 `font_size` 保持逻辑单位，由 Tgfx 映射到物理像素。`EndFrame` 用 `restoreToCount` 恢复并返回 `BackendStatus`（第 7.2 节）。
- `RenderThread` 在 **`Start()` 返回前**初始化逻辑 `ViewportWidth()/ViewportHeight()` 和 `DpiScale()`，并在物理客户区尺寸或 DPI 缩放变化时发布 `EngineEventType::kResize`。`EngineEvent::width/height` 是逻辑 DIP；`dpi_scale` 是本次 resize 时的缩放因子。仅缩放变化仍会发布 `kResize` 并重绘；最小化或零尺寸客户区不发布任何事件。
- `Application` 根据实际初始逻辑视口和每次 `kResize` 设定根尺寸；**`Application::DpiScale()`** 只用于只读遥测或资源选择；**用户代码绝不把坐标乘以它。**

::: warning DPI 由窗口边界统一处理
组件、布局、派发的指针坐标、绘制记录和字号**全部使用逻辑 DIP**；只有 `NativeWindow` 在窗口边界施加一次 `DpiScale()` 画布缩放并转换输入。用户代码与组件代码**不得**把坐标乘以 `Application::DpiScale()`。
:::

## 12. 协程与动画生命周期 {#12-coroutines-and-animation-lifetime}

协程模型见[协程](./coroutines.md)；架构级不变量如下：

- 协程**只在 UI 线程运行**，不得阻塞、加锁或访问 Tgfx；`co_await NextFrame()` 是协程观察帧的唯一方式。
- `Task<T>` 是惰性且仅可移动的；默认构造的 `Task` 没有帧，等待它以默认值完成。等待已移动/已释放/已消费的 task 或 awaiter，或在完成前恢复 awaiter，会递增 **`PromiseBase::AwaitViolations()`** 并返回 `T{}`（或默认值）；默认构造的 Task 不计入。
- **无效的调度器恢复会递增 `CoroutineScheduler::ResumeViolations()` 且绝不改动等待列表**：包括在另一个调度器的 `RunReady` 内调用、没有 handle/owner 的节点，以及停在 `kFrame`/`kTimer` 的节点（例如尚未到期的定时器）。有效的 `Resume` 接受外部等待者（将其解链）或未入队/已就绪节点（就绪唤醒会合并）；被拒绝的节点仍可通过 `BeginFrame` 或之后一次有效的 `Resume` 唤醒。
- **无效的等待者注册在所有构建中 fail closed。** `AddFrameWaiter`、`AddTimer`、`AddExternalWaiter` 以及内部入就绪队列只接受 handle 非空且处于 `kNone` 的节点。空 handle 或已排队/停在任何列表中的节点会被拒绝并计入 `CoroutineScheduler::WaiterViolations()`，且不改动列表、原有状态和注册字段；原注册仍按正常路径唤醒。有效注册从不递增该计数。
- 调度器是侵入式的，预热后对就绪、帧、定时器和外部等待者**零分配**。动画**每个动画一个控制器**，由 `AnimationScheduler` 推进 tick，而不是每帧一个协程；手势识别器是状态机（尚无手势 awaiter）。
- 在终止态控制器上，`AnimationController::Start` 会开始一轮新运行。**`Stop` 是终止性取消**（已完成后再调用是空操作）：它把控制器标记为已完成且已取消，唤醒每个等待者一次，跳过完成回调，并让调度器在下一次 tick 移除它；已处于终止态时 `Wait()` 立即返回。
- `AnimationScheduler` 在 tick 前对控制器做快照；其析构函数和 `Clear()` 会取消并唤醒所保留的控制器。等待者持有弱调度器生命周期令牌；销毁 `CoroutineScheduler` 时会先分离外部等待者并销毁待处理的分离根，因此保留的控制器无法恢复已死的 promise。

## 13. 文本与字体 {#13-text-and-fonts}

v0.2.1 支持 **UTF-8 文本段、单行测量和简单的从左到右整形**；接口为 HarfBuzz 和回退链预留了空间。

- **UI 线程用 `FontMetrics`（FreeType）测量；渲染线程拥有 Tgfx typeface/字体并绘制文本。** 在此 Tgfx 版本中，`TextBlob::MakeFrom` 按码点 1:1 映射，**没有 HarfBuzz 整形、kerning 或连字**；`FontMetrics` 与之镜像（每个码点一个 advance、无 kerning、未映射码点取 `size/2`、处理 UTF-8 尾部、按 face 比例计算行度量）。度量缓存键使用请求字号的**完整浮点位模式**，而不是截断后的整数。
- `Text` 接受可选字体路径；空路径选择窗口默认字体（`Button`/`TextField` 始终使用默认字体）。失败的路径会被记住，并回退到默认字体或确定性度量。`Application::Run` 调用一次 `FontMetrics::Load(config.font_path)`；空路径会尝试 `kDefaultFontCandidates`，失败时记录警告并使用回退度量。
- **度量缓存边界：** **4096 项**、**128 KiB** 保留键字节、每项最多 **4096 字节文本**。溢出时采用带小段 ghost 历史的双代考察/受保护（probation/protected）策略增量淘汰，直到两个限制都满足；更长的文本段会被测量但不缓存。
- **每个 `Text` 缓存自己的 `TextMetrics`。** 缓存键是（文本、字号、字体路径）加上当前 `FontMetrics::Generation()`。布局测量与绘制复用该值，因此未变的 `Text` 每帧都不调用 `FontMetrics::Measure`，也不哈希字符串。`SetText`、`SetFontSize`、`SetFontPath` 只在真实变化时失效；`SetColor` 不影响。`Text::UpdateFrom` 通过这些 setter 刷新。`MetricsCacheHits()`/`MetricsCacheMisses()` 报告复用与重算。默认字体变化由下一次测量或绘制的 generation 检查惰性发现；仅绘制时使用新的 ascent，而不会强制一个本可 O(1) 跳过的布局过程。
- **嵌入器缓存：** 每个请求路径一个 typeface，**包括失败的路径**，外加经过整形的 `TextBlob`，以解析后的 typeface 键、**完整浮点字号**和文本作为键。blob 缓存上限为 **256 项**、**128 KiB** 键字节、每个文本段 **4096 字节**，采用相同的增量淘汰与 ghost 历史。过长的文本段会被整形但不保留；未解析的 typeface 不绘制任何内容；窗口关闭时清空缓存。
- **字号是逻辑 DIP，必须为 `[1, 4096]` 内的有限值。** 无效字号在任何浮点到整数转换之前被拒绝，在布局中使用确定性回退度量，且既不缓存也不整形/绘制。不存在回退链或双向整形（第 19 节）。

## 14. 错误处理 {#14-error-handling}

- **框架 API 通过返回值而非异常报告失败**：`CreateConfig` 返回 `nullptr`；`ConfigError`/`ValidateConfig` 报告配置问题；`RenderThread::Start`/`Submit` 和 `LayoutNode::InsertChild` 返回 `bool`；`Application::Run` 返回非零退出码。`SpscRingQueue` 仅在容量超过最大值时抛出 `std::invalid_argument`；配置中的容量在构造前已校验。重复的兄弟 key 和无效的子节点附加在调试构建中于变更前抛出 `std::invalid_argument`；release 构建在树边界捕获并锁存构建错误（`BuildFailed()`，第 6.2 节），而不是终止进程。
- `Task` promise 在未处理异常时终止；可能跨协程边界失败的代码应返回状态值，而不是抛出异常。
- **配置在两个边界校验：** `CreateConfig` 拒绝无效命令行值、记录原因并返回 null（用法错误退出码 2）；`ValidateConfig` 检查直接构造的 `Config`；`Application::Run` 校验配置与根，失败时返回 1。范围见第 15 节。
- **故障按 fail closed 处理。** 故障（控制事件溢出、窗口创建失败、surface 初始化失败或 `BackendStatus` 回放/提交失败）使引擎转入 `Failed`、上报 `kError` 并停止接受帧；release 构建不会 `std::abort`。失败帧递增 `FramesFailed()`，绝不计为已完成。**调试构建断言不变量**；release 构建使用计数器和有定义的兜底行为。
- **回放超时是致命的，不是延迟帧：** UI 停止、返回 1、把原因写入 `Application::LastError()`，并且绝不为渲染线程可能仍拥有的帧分配替代帧。对在途帧调用 `BeginPass`/`PaintContext` 会保持上一次 pass 不变并递增 `reuse_violations`；跨线程的 `WidgetTree` 调用会递增 `ThreadViolations()`。`NativeWindow::EndFrame()` 通过 `BackendStatus`（`BackendErrorCode` + 消息）报告回放/提交失败，而不是返回 void。
- **顶层应用失败会绘制诊断。** `WidgetTree::PaintErrorBar()` 把锁存的构建错误画成底部条；`Application::Run` 会在新的错误帧中绘制该条（或针对捕获异常、引擎错误、超时的等价诊断条）并返回非零。构建失败与捕获到的异常记录在 `Application::LastError()`。
- **命令预算溢出、文本 arena 溢出和可丢弃事件丢失会被计数并记录**（警告限频，见第 7.1 节）。控制事件溢出会使引擎故障并上报合成的 `kError`；可丢弃事件丢失本身绝不会导致运行失败。

## 15. 公共 API 概览 {#15-public-api-sketch}

根模块 `lume` 再导出稳定接口；内部符号仍可供测试导入，但不属于兼容性契约。当前 `Config` 字段及默认值如下：

```cpp
namespace lume {
struct Config {
  std::string window_title{"Lume"};
  std::uint32_t window_width{1280};   // 逻辑 DIP
  std::uint32_t window_height{720};   // 逻辑 DIP
  std::uint32_t target_fps{60};
  std::uint32_t max_frames{0};        // 循环 tick 数；0 = 不限制
  std::size_t command_capacity{64};   // 命令环；对应 flag render_queue_capacity
  static constexpr std::size_t kDefaultCommandBudget = 16 * 1024;
  std::size_t command_budget{kDefaultCommandBudget};
  std::size_t event_capacity{256};    // 控制事件环
  static constexpr std::uint32_t kDefaultReplayTimeoutMs = 5000;
  std::uint32_t replay_timeout_ms{kDefaultReplayTimeoutMs};  // 0 = 不设截止时间
  std::string font_path;
};

auto CreateConfig(int* argc, char*** argv) -> std::shared_ptr<Config>;
auto ConfigError(const Config& config) noexcept -> std::string_view;
auto ValidateConfig(const Config& config) noexcept -> bool;

class Application {
 public:
  explicit Application(std::shared_ptr<const Config> config = nullptr);
  ~Application();
  Application(const Application&) = delete;
  Application& operator=(const Application&) = delete;

  // 阻塞调用线程，该线程随后成为 UI 线程。
  auto Run(std::shared_ptr<Widget> root) -> int;  // 输入无效、构建/引擎错误或超时时返回 1
  void AddAnimation(std::shared_ptr<AnimationController> controller);
  void Schedule(Task<void> task);
  void Stop();
};
}  // namespace lume
```

`Application` 还导出只读遥测：`SubmittedFrames()`、`SkippedFrames()`、`DroppedCommands()`、`DroppedTextBytes()`、`DropWarnings()`、`LastError()` 和 `DpiScale()`；`FrameGovernor` 与 `DropWarningLimiter` 从 `lume.app` 导出。组件是可变节点，拥有强引用子节点和弱引用父节点；`Widget::Options` 和 `Build()` 工厂负责配置它们。`Key`、`ReconcileChildren`、`BuildWidgets()`/`BuildChildren()`、`UpdateFrom()`/`OnUpdate()` 实现保留（第 6.2 节）；见[组件与输入](./widgets.md)。

运行时 flag 由 `mcpplibs.cmdline` 解析：

| **Flag** | **Config 字段** | **默认值与校验范围** |
| --- | --- | --- |
| `target_fps` | `target_fps` | **60**；`1..1000` |
| `max_frames` | `max_frames` | **0**（不限制）；统计循环 tick 数，不是已绘制帧数 |
| `render_queue_capacity` | `command_capacity` | **64**；`2..1048576` |
| `command_budget` | `command_budget` | **16384**；`64..16777216` |
| `event_queue_capacity` | `event_capacity` | **256**；`16..1048576` |
| `replay_timeout_ms` | `replay_timeout_ms` | **5000**；`0`（不限制）到 `600000` |
| `font_path` | `font_path` | 空；适用平台候选字体 |

窗口标识和尺寸由应用代码在 `CreateConfig` 返回的 `Config` 上设置，不通过 flag。`--help`/`--version` 退出码为 0；用法错误打印到 stderr 并退出码 2；语义范围错误由 `CreateConfig` 记录并返回 null。

## 16. 构建、打包与 CI/CD {#16-build-packaging-and-cicd}

包使用 **mcpp 2026.12.18.1** 构建（CI 固定版本；`mcpplibs.os` 0.4.14 需要 mcpp >= 2026.12.13.1 并拉取 openkal 0.27.1）：`mcpp build`、`mcpp test` 和 `scripts/bench.sh`（`mcpp test --profile release`）。产物与后端支持见[打包](./packaging.md)和[图形后端](./backends.md)；贡献流程与文档约定见[参与贡献](./contributing.md)和[文档规范](./style.md)。

### 构建程序与第三方依赖 {#build-program-and-thirdparty}

- `build.mcpp` 是**模块优先**的：它导入 `std`、类型化的 `mcpp` API 和 `mcpplibs.os`（没有 C 头文件或原始指令字符串）。平台选择使用 `mcpplibs::os::is_windows`/`is_linux`/`is_macos`；`LUME_*` 覆盖使用 `mcpplibs::os::env::get`；根目录来自 `mcpp::manifest_dir()`。`tools/mcpp-os-link` 是仅用于构建的辅助工具，用来绕过上游 mcpp 的一个 Windows 链接 flag 问题。
- **`mcpp.toml` 设置 `dialect_cxxflags = ["-fno-rtti"]`**，因此预编译的 `std` BMI、所有库翻译单元与所有测试翻译单元都禁用 RTTI。测试使用基于 TypeId 的 `lume::test::Cast<T>` 辅助函数向下转型，而不是 `std::dynamic_pointer_cast`；库的协调流程不再使用 `typeid` 或 `dynamic_cast`。
- **第三方根目录：** `LUME_THIRDPARTY_DIR`；否则当 Lume 嵌套在 `<project>/thirdparty/Lume` 且包含 `tgfx/include` 时使用其父目录；否则使用 `<package>/thirdparty`。**安装树：** `LUME_INSTALL_DIR`；否则在 Windows 上若存在 `<thirdparty>/_install-windows` 则使用它，否则使用 `<thirdparty>/_install`；其他平台使用 `<thirdparty>/_install`。缺少 `<install>/lib` 时以非零退出，并指出该树和覆盖变量。
- 平台与后端来自 `<install>/lume_backend.txt`。键值标记为两行 `platform=<os>` 与 `backend=<backend>`：`platform` 必须等于 `mcpp::target_os()`（`windows`、`linux`、`macos`），`backend` 必须在该平台有桥接（`windows=opengl/vulkan/d3d12`、`linux=opengl`、`macos=opengl/metal`）。缺少行、未知键/值、重复键或平台/后端不匹配都会失败并指出该标记。不存在或为空仍表示 **OpenGL**，旧的单行后端名仍可读取。标记选择匹配的桥接翻译单元和链接集：只有 `opengl` 链接 `opengl32`，只有 `d3d12` 链接 `d3d12`/`dcomp`/`d3dcompiler`/`dxgi`，Vulkan 两者都不链接。`scripts/check-backend-marker.sh <install-dir|marker-file> <platform> <backend>` 是独立检查。`LUME_BACKEND` 只配置原生栈；`scripts/build-thirdparty.sh` 构建 `thirdparty/_install`；`LUME_BUILD_DIR`/`LUME_INSTALL_DIR` 用于选择其他树。
- **原生第三方依赖锁定：**`scripts/fetch-backend-deps.sh`（由 `scripts/build-thirdparty.sh` 为每个后端调用）把 **FreeType 2.14.3**（`0a0221a1`）从 `thirdparty/tgfx/DEPS` 获取到 `thirdparty/tgfx/third_party/freetype`；Lume 不再有独立的 `thirdparty/freetype` 子模块。着色器 payload（shaderc、SPIRV-Cross、Vulkan-Headers、volk、VulkanMemoryAllocator）仅为非 OpenGL 后端获取。新版 FreeType 在 Apple Clang `-Werror` 下可干净构建，因此移除了旧的 Apple `FTPath.cpp` `-Wno-error` 覆盖。
- **Taitank 源码**在存在时从 `<thirdparty>/taitank/src` 编译，否则从 `<package>/taitank-src` 编译（归档布局）。**恰好编译一个窗口适配器**：`platform/win32.cpp`、`platform/linux.cpp`，或 `platform/macos_bridge.cpp` 加 `platform/macos.mm`；其他平台使用 `platform/stub.cpp`。适配器只负责平台：返回不透明的 `PlatformNativeSurface`，从不包含 Tgfx。**恰好编译一个后端桥接**（`src/embedder/tgfx_bridge_<platform>_<backend>.cxx`）加 `tgfx_bridge.cpp`；公共桥接拥有兼容性表、校验 surface，并在平台窗口线程上创建 Tgfx 窗口。`build.mcpp` 只输出**私有** include 目录和链接库；Tgfx 是实现细节。
- 默认发布归档在 `_install` 中携带 Linux OpenGL，在 `_install-windows` 中携带 Windows MinGW OpenGL；每个变体携带一个匹配的 `_install` 及其后端标记。

### 脚本与门禁 {#scripts-and-gates}

除 `scripts/emit-xpkg.py` 和 `scripts/refresh-gitdiagram.py` 外，所有脚本都是 bash。

`scripts/check.sh` 提供 `--fast`（版本、ASCII、格式）、`--tidy`、`--package`、`--sandbox` 和 `--all`；`scripts/bench.sh` 是 release 预算门禁（第 17 节）。

- `format.sh` 检查已跟踪的 C++/`.mcpp` 文件；`check-ascii.sh` 覆盖 `thirdparty/` 之外的源码、脚本、清单、文档和 CI 文件。`tidy.sh` 对每个已跟踪的 `*.cpp`/`*.cppm` 做 lint，或记录排除项；`LUME_TIDY_DIFF_BASE` 把 diff 映射到受影响的翻译单元（`src/**` → 库 unity，`tests/<name>.cpp` → 其 TU，被 lint 的适配器 → 其 TU；共享头文件、工具、工作流和 thirdparty → 全集）；`LUME_TIDY_DRY_RUN=1` 打印选择结果，`LUME_TIDY_SHARD=<i>/<n>` 分片；任何被 lint 的 TU 都不得输出 skip。
- `check-version.sh` 检查 `mcpp.toml`、`kLumeVersion`、[发布说明](./release-notes/v0.2.1.md)标题、`CHANGELOG.md` 和 README 链接。`check-package.sh` 按 fail closed 处理（[打包](./packaging.md)）；`check-sandbox.sh` 在全新的 `MCPP_HOME` 中验证已发布包（隔离的 `mcpp self env`、`mcpp self doctor`、descriptor 与资源 SHA-256、GCC 16.2、`mcpp new` 消费者），当索引缺少该版本时报告 **SKIP，绝不报告通过**。

### CI 与 CD {#ci-and-cd}

- **`.github/workflows/ci.yml`** 在 push、PR、夜间定时（**每日 03:17 UTC**）和 `workflow_dispatch` 时触发。仅文档变更（`**.md`、`docs/**`、`LICENSE`、`.github/ISSUE_TEMPLATE/**`）在 push/PR 时跳过；定时任务始终运行。并发按 `(event, ref)` 组取消较旧的运行，因此 `main` 的夜间与推送运行不会互相取消。
- **`lint`** 运行 `scripts/check.sh --fast`。**`tidy`** 分为两个并行分片（`LUME_TIDY_SHARD=0/2`、`1/2`，`LUME_TIDY_JOBS=4`），运行 `scripts/check.sh --tidy`。PR 设置 `LUME_TIDY_DIFF_BASE`，只 lint 受影响的 TU；push、tag、手动触发和夜间运行使用全集。
- **`build`** 调用 `.github/workflows/build.yml`（Linux、Windows/MinGW 与 macOS arm64 OpenGL）：原生第三方依赖（Linux/Windows 先校验 key/SHA-256/布局/标记并使用滚动 payload，再回退到 Actions 缓存，最后回退到源码构建）、Lume 构建、`scripts/test.sh`、`scripts/bench.sh`；Linux 还运行 `scripts/check-package.sh`。CD 上传 `lume-linux-payload`/`lume-windows-payload`；macOS 环节不上传任何内容，也没有滚动资源（FreeType 2.14.3 修复 Apple Clang `-Werror` 问题后，macOS CI 已恢复，与 Linux/Windows 一同运行）。macOS 测试是无头的（假窗口 seam），因此 CGL 窗口呈现会被编译/链接，但不会在 CI 中实际展示。
- **`sandbox-consistency`**（Linux、Windows）在推送到 `main`、`v*` 标签和手动触发后运行；PR、夜间运行和 CD preflight 会跳过它，因为公开包在发布前不可能存在。
- **`.github/workflows/payloads.yml`** 在相关的 `main` 推送和手动触发时发布滚动 `native-{linux-x64-gl,windows-x64-gl,windows-x64-vulkan,windows-x64-d3d12}.tar.zst`、`native-payloads.json` 和 `SHA256SUMS`。发布任务串行执行；只有 `publish` job 拥有 `contents: write`，且仅在 `main` 上。
- **`.github/workflows/backend-payloads.yml`** 可复用（`workflow_call`、`workflow_dispatch`），在隔离的 `_build-<backend>`/`_install-<backend>` 树中构建 Windows Vulkan 与 D3D12 payload，并上传 `lume-payload-windows-x64-vulkan` 和 `-d3d12`。
- **`.github/workflows/cd.yml`** 在 `v*` 标签和带 tag 输入的手动触发时运行；并发不会取消进行中的运行。Job：`preflight`（版本、ASCII、格式、完整 tidy）、`build`（复用矩阵，包含两个 OpenGL payload 上传）、`payloads`（Windows Vulkan/D3D12）和 `release`（依赖前三者）。`release` 要求存在 `docs/release-notes/v<tag>.md`；`scripts/package-matrix-release.sh` 构建默认合并归档，以及 `-linux-x64-gl`、`-windows-x64-gl`、`-windows-x64-vulkan` 和 `-windows-x64-d3d12` 归档，并包含 `release-matrix.json`、Form A descriptor 和 `SHA256SUMS`，这些内容会被发布。**Linux Vulkan 与 macOS 按设计排除在发布矩阵之外**；macOS OpenGL/CGL 仅作为 CI 构建/测试门禁（不发布 payload），Metal 仍属实验性且不在 CI 中构建。
- **`.github/workflows/gitdiagram.yml`** 从 GitDiagram 的 Markdown 孪生版本刷新 README 与架构页面中生成的 Mermaid 流程图，**每日 04:23 UTC** 及手动触发，仅当块发生变化时提交。`GITDIAGRAM:MERMA:START`/`END` 之间的块是生成的；不要手动编辑。

::: info CI 与 CD 的定时和边界
`ci.yml` 的夜间任务在**每日 03:17 UTC** 运行，GitDiagram 工作流在**每日 04:23 UTC** 运行；两者都支持手动触发。仅文档变更会跳过 push/PR 的 CI，但定时任务始终运行。`release` 只在存在 `docs/release-notes/v<tag>.md` 时发布，**Linux Vulkan 与 macOS 按设计不在发布矩阵中**。
:::

## 17. 性能预算 {#17-performance-budgets}

在 4 核桌面、release 构建下测得。组件基准树包含 10k 个节点和一条 40 层深的纵向链（spine）；文本基准测量一条短 ASCII 行。`tests/bench_budget.h` 重述每一行。

| **路径** | **预算** |
| --- | --- |
| SPSC push+pop，同核 | 每对 <= 12 ns |
| SPSC push+pop，跨核 | 每对 <= 60 ns |
| 帧编码（10k 条命令） | <= 0.6 ms |
| Taitank 布局（5k 节点） | <= 1.2 ms |
| 组件叶子脏布局（10k 节点，40 层深） | <= 5.0 ms |
| 组件空闲布局 | 每次调用 <= 100 ns |
| 组件 `PaintTree` 绘制（10k 节点） | 每帧 <= 0.6 ms |
| 文本测量（短 ASCII 行） | <= 500 ns |
| 协程恢复 | 每次恢复 <= 25 ns |
| 稳态帧分配 | 0 |
| 命令环溢出 | 压测中为 0 |
| UI 线程唤醒到出帧 | <= 1.0 ms p99 |

**增量布局**（`tests/test_bench_widget_incremental.cpp`）：对于 10k 节点、40 层深且只有一个脏叶子的树，边界刷新访问 **41 个组件并跳过 40 个干净子树**；计数**与干净子树大小无关**（128 到 32768 个叶子），并由确定性测试强制保证。Lume 的像素转换也是选择性的（`LayoutNode::LastLayoutStats()`）：Taitank 带缓存的 `LayoutImpl` 重算脏路径后，干净且未移动的子树作为一个单元跳过。Taitank 自己的 flex 行分配与对齐工作仍属第三方开销；重算的容器可能改写其直接子节点的缓存位置，此时转换会访问这些子节点。10k 节点叶子脏布局行保持 **<= 5.0 ms** 预算。

**零分配行：** 空闲布局、向复用的 `Frame` 执行 `PaintTree`，以及未变树帧路径（`test_bench_widget`）；10k 条命令的帧编码加回放（`test_bench_frame`）；协程热恢复（`test_bench_coroutine`）。组件叶子脏布局是**仅信息项**（Taitank 会重建 flex 行）。`tests/bench_alloc.h` 统计普通和数组 `new`；过度对齐的分配不计入。

**稳态指未变树帧路径**；两种 profile 中的分配计数可比，因此零分配检查也适用于 dev 构建。**计数器不可用即失败，不是通过**：只有计数器处于活动状态且观测为零时，该行才通过。

基准打印 `name=value` 行，包含实测值、文档预算、门禁预算、CI 余量（**5x**，允许 **2-5x**）和状态。`scripts/bench.sh` 运行 release profile，超过门禁预算即失败；普通 `mcpp test` 运行 dev profile，打印 `status=unoptimized`，且不会因此失败，因为 -O0 计时不可比。**SPSC 与唤醒到出帧行仍是按需测量的设计目标**；压测不断言计时。

::: tip 零分配行怎么判
**稳态指未变树帧路径。** 空闲布局、向复用 `Frame` 的 `PaintTree`、10k 命令的帧编码加回放和协程热恢复属于零分配行；**组件叶子脏布局只是信息项**，因为 Taitank 会重建 flex 行。**计数器不可用即失败**：只有计数器处于活动状态且观测为零，该行才算通过。
:::

## 18. 测试 {#18-testing}

测试二进制位于 `tests/` 下。新测试与基准使用 `tests/test_support.h`（`LUME_CHECK`、`LUME_CHECK_EQ`、`LUME_TEST`），失败时打印源位置、表达式和值，并在检查失败后继续运行；旧二进制仍使用手写辅助函数。

- **引擎、基础库、布局、文本与组件：** 引擎状态/事件、帧节拍与在途复用、销毁、配置校验；SPSC、调度器、任务、协程、动画生命周期；Taitank flex、布局树、坐标单位、增量布局、文本度量/一致性/缓存；组件树、状态层、Key/协调、构建工厂、脏传播、回调，以及按钮/裁剪/悬停/手势/多指针/文本字段/语义。
- **DPI 与基准：** `test_coordinate_units`、`test_dpi_scaling`、`test_bench_frame`、`test_bench_layout`、`test_bench_coroutine`、`test_bench_widget`、`test_bench_text`、`test_bench_widget_incremental`、`test_budget_contract` 和 `test_fail_closed.sh`；release profile 强制执行第 17 节。

测试是 mcpp 测试二进制；当 release profile 的测量超过门禁预算时，基准以非零退出码失败。**目前还没有离屏渲染测试**（第 19 节）。

## 19. 延后事项与已知限制 {#19-deferred-and-known-limitations}

以下内容**尚未实现，也不属于 v0.2.1 契约**。

- **手势竞技场与完整多点触控：** 一个 `GestureDetector` 只跟踪一个指针；没有手势竞技场或捏合/旋转识别器，适配器只发出指针 id 0（触摸/笔 id 尚未接线）。借助逐指针捕获，两个检测器已经可以同时拖动。
- **OS 无障碍桥接：** 语义词汇和 `WidgetTree::Semantics()` 已存在，但 UIA/AT-SPI/NSAccessibility 桥接、动作分发、live-region 失效通知和树同步尚未接线。
- **非 Win32 IME：** Win32 预编辑已接线；X11 XIM 预编辑、macOS marked text 和候选窗定位尚未接线。
- **增量布局限制：** Lume 的边界刷新与像素转换会跳过干净子树，但 Taitank 自己的 `LayoutImpl` 仍遍历脏路径，而其对齐流程可能触及重算容器的直接子节点。`ScrollView` 仅支持纵向，由 `SetScrollOffset`/`ScrollBy`/拖动驱动；尚无滚轮事件、横向滚动、滚动条或惯性动画。
- **文本范围：** 仅单行 UTF-8；没有 Home/End、按词移动、剪贴板、撤销/重做、双击选择、bidi、HarfBuzz 整形、连字、kerning、字体回退链或多行绘制。
- **`RenderThread::Wait()` 无界：** 没有超时或进程内逃逸；卡死的驱动需要终止进程或外部看门狗。
- **macOS、DPI 与其他：** macOS arm64 OpenGL/CGL 在 CI 中构建并运行无头测试，但不会在真实 macOS 主机上实际展示窗口，macOS Retina 缩放仍被延后（实际为 **1.0**）；Linux/X11 缩放检测同样被延后。Linux Vulkan 在固定的 Tgfx 版本中不可用，Windows Vulkan/D3D12 与 Metal 未在 CI 中做运行时测试（[图形后端](./backends.md)）。
- **渲染范围：** 没有 transform、opacity、image、path、line 或 resource-handle 命令（只有第 10 节中的六种），没有帧槽或流水线；错过展示仍是致命错误。
- **离屏视觉冒烟测试：** 尚不存在 64x64 离屏渲染测试。
