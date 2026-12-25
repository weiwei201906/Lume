# 组件

一个 Lume 组件拥有一个 Taitank 布局节点和零个或多个子节点；一个 `WidgetTree` 为一个已挂载的根节点负责输入路由、焦点、捕获和生命周期。本页是 API 与行为契约。子节点由 `shared_ptr` 持有，并持有一个 `weak_ptr` 父节点和非拥有型 `ParentRaw()`，因此树中不存在环。一个组件**至多属于一个 `WidgetTree`**；一棵树属于**构造它的线程**（UI 线程），其中焦点、悬停、点击目标、捕获和绘制代数都**按树隔离**。错误的跨线程公共调用会被拒绝并计入 `WidgetTree::ThreadViolations()`。组件是可变节点，通过 `Widget::Options` 和带类型的 `Build()` 工厂构建；状态层增加了 `StatefulWidget`、`StatelessWidget` 和 `State<W>`（见 [architecture.md](./architecture.md#6-ownership-and-lifetime)）。

## 组件基类 {#widget-base}

`lume.widget` 导出 `Widget`、`Widget::Options`、`WidgetTree`、状态层、`WidgetRegistry` 和无障碍类型。

| 分组 | API |
| --- | --- |
| 树、布局、分发 | `AddChild`, `RemoveChild`, `AdoptTree`, `Tree`, `Children`, `Parent`, `ParentRaw`, `Bounds`, `Layout`, `PaintTree`, `HitTest` |
| 布局样式 | `SetWidth`, `SetHeight`, `SetMinWidth`, `SetMaxWidth`, `SetMinHeight`, `SetMaxHeight`, `SetFlexGrow`, `SetFlexShrink`, `SetFlexBasis`, `SetPadding`, `SetMargin`, `SetFlexDirection`, `SetFlexWrap`, `SetJustifyContent`, `SetAlignItems`, `SetAlignSelf`, `SetVisible` |
| 绘制、焦点、输入 | `SetBackground`, `SetOpacity`, `SetClipToBounds`, `SetFocusable`, `SetOnClick`, `RequestFocus`, `ReleaseFocus`, `ClearFocus`, `Focused`, `IsFocused`, `SetClickTarget`, `ClickTarget`, `OnPointerEvent`, `OnPointerCancel`, `OnHoverEvent`, `OnKeyEvent` |
| 身份与构建 | `SetKey`, `TypeId`, `TypeTag<T>`, `IsBuildable`, `SetSemanticLabel`, `SetSemanticRole`, `SetSemanticActions`, `SetSemanticFlags`, `Apply`, `Options`, `Options::Build`, `ReconcileChildren`, `HasOnClick`, `ClipToBounds`, `InvalidChildAttempts`, `InvalidChildWarnings` |

- **`AddChild`** 忽略 `nullptr`、自身、祖先节点和已有子节点；属于另一个父节点的子节点会被重新挂到新父节点。向已测量的叶子节点（如 `Text`）插入子节点会被忽略。重复的兄弟 `Key` 会在任何改动前抛出 `std::invalid_argument`。**`RemoveChild`** 会分离并卸载子树，销毁其 State。`AdoptTree(tree)` 关联一棵子树（`nullptr` 表示分离）。
- 布局样式 setter 更新 Taitank 并标记布局为脏；**重复设置相等的值是空操作**（NaN 等于 NaN）。`SetBackground`、`SetOpacity`（钳制到 `[0, 1]`）和 `SetClipToBounds` 只影响绘制；裁剪需主动开启，`Button` 默认开启。`SetVisible(false)` 清除子树的焦点、悬停、点击目标和捕获，**但不会卸载 State**。
- `SetFocusable(false)` 释放焦点。`RequestFocus` 对不可聚焦的组件会被拒绝；`ReleaseFocus` 只清除此组件的焦点；`ClearFocus` 清除整棵树的焦点。焦点变化会标记绘制为脏；`SetOnClick`、`SetKey` 和语义 setter 从不标记为脏。
- 静态辅助函数（`ClearFocus`、`Focused`、`IsFocused`、`SetClickTarget`、`ClickTarget`）先在**调用线程**的树中查找，再到**线程局部的分离槽位**中查找；优先使用 `WidgetTree` 的方法。

## 具体组件 {#concrete-widgets}

| 模块 | 组件 | 关键 API |
| --- | --- | --- |
| `lume.widget.row` / `.column` | `Row`、`Column` | `Build(Options)`；构造函数设为 flex 行/列 |
| `lume.widget.text` | `Text` | `SetText`, `SetColor`, `SetFontPath`, `SetFontSize`, `Value`, `Build` |
| `lume.widget.button` | `Button` | `SetLabel`, `SetTextColor`, `SetCornerRadius`, `SetFontSize`, `SetOnHover`, `IsHovered`, `Build` |
| `lume.widget.text_field` | `TextField` | `SetText`, `SetPlaceholder`, `SetFontSize`, `SetOnChanged`, `SetOnSubmit`，选区/预编辑/滚动 API，`Text`, `Build` |
| `lume.widget.spacer` | `Spacer` | `Build(Options)`；构造函数设为 `flex-grow: 1` |
| `lume.widget.scroll_view` | `ScrollView` | `SetChild`, `Child`, `SetScrollOffset`, `ScrollBy`, `ScrollOffset`, `ContentHeight`, `MaxScrollOffset`, `SetDragThreshold`, `Build`；见下文 ScrollView |
| `lume.gesture` | `GestureDetector` | `SetChild`, `SetDragThreshold`, `SetOnTap`, `SetOnDragStart`, `SetOnDragUpdate`, `SetOnDragEnd` |

```cpp
Text(std::string text, float font_size = 18.0F, Color color = Color::FromRgba8(235, 238, 245),
     std::string font_path = {});
Button(std::string label = "Button", std::function<void()> on_click = nullptr);
TextField(std::string placeholder = "", float font_size = 16.0F);
```

- `Text` 是已测量的叶子节点，添加子节点会被忽略。`SetText`、`SetFontPath` 和 `SetFontSize` 标记布局为脏；`SetColor` 标记绘制为脏。
- `Button` 初始高度 44、内边距 12、圆角半径 8、字体大小 16，并且**默认裁剪**（`SetClipToBounds(true)`）。`SetLabel` 标记布局为脏；`SetTextColor`、`SetCornerRadius`（负值钳制为 0）和 `SetFontSize` 标记绘制为脏。设置 `on_click` 会让 `Button` **启用**：它会参与命中测试、消费按下/抬起，绘制按下和悬停状态，并在内部抬起时触发 `on_click`。**清除它会使 `Button` 禁用**：命中测试会跳过它，因此可点击的祖先或更早的兄弟节点会接收手势；它绝不捕获或消费按下/抬起。`SetOnHover` 接收进入/离开事件，不影响命中测试；`IsHovered()` 报告启用状态下的悬停。
- `TextField` 初始高度 44、内边距 12、可聚焦，角色为 `kTextField`。`SetPlaceholder` 标记布局为脏；`SetFontSize` 标记绘制为脏并重置光标宽度缓存；`SetText` 总是发出通知。
- `GestureDetector` 一次只跟踪一个指针。`SetChild` 替换其唯一子节点并标记布局为脏；`SetDragThreshold` 钳制为非负值（默认 6），与回调 setter 一样不会标记为脏。取消会重置跟踪，且不触发回调。

### ScrollView {#scrollview}

`ScrollView` 是纵向滚动容器：Taitank 节点是带 `Overflow::kScroll` 的列，子节点测量时去掉视口主轴高度约束并保持自然高度，视口保持确定高度。它裁剪到自身边界，并把每个子节点的绝对边界平移 `-ScrollOffset()`，因此绘制、语义与命中测试共享同一组几何，无需额外 transform。

| API | 契约 |
| --- | --- |
| `Build(Options)` | 应用基础选项，再把 `Options::children` 作为滚动内容挂载（与 `Column::Build` 相同）。 |
| `SetChild(child)`, `Child()` | 用单个内容组件替换全部子节点（`nullptr` 清空）；`Child()` 返回第一个子节点。 |
| `SetScrollOffset(offset)`, `ScrollBy(delta)`, `ScrollOffset()` | 逻辑 DIP 的纵向偏移。非有限值被忽略；结果钳制到 `[0, MaxScrollOffset()]`；改变后标记布局为脏以刷新平移后的边界。 |
| `ContentHeight()`, `MaxScrollOffset()` | 已布局内容高度（子节点 bottom 最大值）与 `max(0, ContentHeight() - Bounds().Height())`。 |
| `SetDragThreshold(threshold)` | 拖动阈值（DIP，默认 **6**）；负值/非有限值被忽略。 |

- 偏移改变后，下一次 `Widget::Layout` 会平移内容及全部后代；`BeforeChildrenLayout()` 在内容或视口高度变化后钳制偏移，因此隐藏/删除行或缩放视口会自动减小偏移。
- 绘制带上视口 `Save`/`ClipRect`/`Restore`，视口外的部分被裁剪，完全离开视口的子节点被跳过；命中测试检查视口与平移后的子边界，视口外即使平移后的内容边界延伸也不算命中。
- 拖动一次跟踪一个指针；纵向移动超过阈值后，清除该指针待定的点击目标（不释放捕获），继续按指针位移滚动，抬起结束且不点击子节点。未超过阈值的点按仍照常到达子节点。**尚无鼠标滚轮事件**；滚动来自编程接口或指针拖动。

## Options 与 `Build()` 工厂 {#options-and-build-factories}

`Widget::Options` 是可复用的值配置；每个 `With...` 方法都是 `const` 并返回修改后的副本。

```cpp
auto base = lume::Widget::Options().WithPadding(12.0F);
auto title = lume::Text::Build(base.WithText("Settings").WithFontSize(22.0F));
auto action = lume::Button::Build(base.WithLabel("Save").WithOnClick([] {}));
auto root = lume::Column::Build(base.WithChildren(lume::Children(title, action)));
```

`base` 保持不变。`WithChildren` 接收 `shared_ptr<Widget>` 的 vector；`Children(...)` 打包可转换的参数；复用选项会挂载**相同的子节点**。`Options::Build()` 构建纯 `Widget`；带类型的工厂先合并默认值，再依次应用 `Widget::Apply`（基础字段）、组件专属字段和子节点。

::: tip 复用 Options
每个 `With...` 都返回修改后的副本，`base` 保持不变；但用同一份 Options 构建多个组件会共享其中的**同一批子节点**。需要彼此独立的子树时，请分别调用 `Children(...)`。
:::

### 基础选项 {#base-options}

| 选项字段 | `With...` | 作用 |
| --- | --- | --- |
| `key` | `WithKey` | 兄弟节点身份 |
| `width`, `height`, `min_width`, `max_width`, `min_height`, `max_height` | `WithWidth`, `WithHeight`, `WithMinWidth`, `WithMaxWidth`, `WithMinHeight`, `WithMaxHeight` | 显式尺寸与边界 |
| `flex_grow`, `flex_shrink`, `flex_basis` | `WithFlexGrow`, `WithFlexShrink`, `WithFlexBasis` | flex 尺寸 |
| `padding`, `margin` | `WithPadding`, `WithMargin` | 均匀间距 |
| `flex_direction`, `flex_wrap`, `justify_content`, `align_items`, `align_self` | `WithFlexDirection`, `WithFlexWrap`, `WithJustifyContent`, `WithAlignItems`, `WithAlignSelf` | 容器轴、换行、对齐 |
| `visible`, `focusable`, `clip_to_bounds`, `on_click` | `WithVisible`, `WithFocusable`, `WithClipToBounds`, `WithOnClick` | 可见性、焦点、绘制裁剪、点击回调 |
| `background`, `opacity` | `WithBackground`, `WithOpacity` | 填充；不透明度钳制到 `[0, 1]` |
| `semantic_label`, `semantic_role`, `semantic_actions`, `semantic_flags` | `WithSemanticLabel`, `WithSemanticRole`, `WithSemanticActions`, `WithSemanticFlags` | 无障碍元数据 |

### 组件专属选项 {#widget-specific-options}

工厂会忽略组件不具备的专属字段；基础字段始终生效。

| 选项字段 | `Text` | `Button` | `TextField` | `Row`/`Column`/`Spacer` | `Options::Build()` |
| --- | --- | --- | --- | --- | --- |
| `text`, `label`, `placeholder`, `font_path` | `text`, `font_path` | `label` | `text`, `placeholder` | 忽略 | 忽略 |
| `font_size` | 测量与绘制 | 绘制 | 绘制与光标 | 忽略 | 忽略 |
| `text_color`, `corner_radius` | 文本颜色 | 文本颜色、圆角半径 | 忽略 | 忽略 | 忽略 |
| `on_changed`, `on_submit` | 忽略 | 忽略 | 回调 | 忽略 | 忽略 |

`TextField::Build` 先设置 placeholder 和字体大小（对应构造参数），应用基础选项，然后应用初始文本、回调和子节点。该初始文本是字段用于带 Key 保留的**已配置文本**：重建后的字段会保留当前文本/光标，除非重建配置要求不同的文本。

## WidgetTree、焦点与指针路由 {#widgettree-focus-and-pointer-routing}

`Application` 拥有一个 `WidgetTree`，并挂载传给 `Run(root)` 的根节点。测试和嵌入方直接挂载根节点、布局并分发事件：`tree.Mount(root); root->Layout(width, height); tree.DispatchPointer(event);`。

| API | 契约 |
| --- | --- |
| `Mount(root)`, `Unmount()`, `Root()`, `IsMounted()` | 接管或分离根子树，修复 `Parent()` 链接，并清除焦点、悬停、点击目标、捕获和待处理的构建。`Unmount` 保留分离子树内部的父链接。 |
| `DispatchPointer(event)`, `DispatchKey(event)` | 生产环境的路由入口；返回是否有组件处理了事件。 |
| `Build()`, `MarkNeedsBuild(widget)`, `PendingBuilds()` | 执行一次有界重建（见[状态层](#state-layer)）；调度一个已挂载组件的重建；返回排队中的重建数量。 |
| `RequestFocus`, `ClearFocus`, `Focused`, `IsFocused`, `SetClickTarget`, `ClickTarget`, `PointerCapture` | 焦点与按指针路由。`RequestFocus` 忽略空、不可聚焦和外来组件；无参的点击/捕获形式面向指针 0。 |
| `Hovered()`, `Semantics()`, `Generation()` | 未捕获鼠标悬停的组件；无障碍快照；按树的绘制代数。 |
| `OwnerThread()`, `IsOwnerThread()`, `ThreadViolations()` | UI 线程归属与累计的错误线程调用次数。 |

### 指针路由 {#pointer-routing}

1. **按下：** 取消同 id 的在途手势（沿其捕获链向上传递 `OnPointerCancel(event)`），然后对根节点做命中测试。命中测试会跳过不可见、越界以及 `HitTestSelf() == false` 的组件（例如没有回调的 `Button`）；子节点仍可被命中；无命中时事件保持未处理。否则命中组件成为**该指针的捕获目标**，在固定的“目标到根”链上最近的 `HasOnClick()` 组件成为**该指针的点击目标**，按下事件向上冒泡直到被处理。
2. **移动与抬起：** 投递给该指针的捕获目标，并沿固定链冒泡。抬起时，清除该指针的点击目标和捕获，然后在抬起处理函数之后沿链运行 `OnPointerCancel(const PointerEvent&)`。分离或隐藏会先取消手势；不会有抬起事件到达过期状态。
3. **点击：** `Widget::OnPointerEvent` 为每个组件跟踪一次按压（忽略第二个指针），设置按下状态，并在可聚焦时于按下时请求焦点；抬起时仅当按压始于此组件、此组件是该指针的点击目标且点位于 `Bounds()` 内时才调用 `on_click`。回调以快照方式调用。
4. **悬停：** 未捕获鼠标（`pointer_id` 为 0）的移动会更新 `Hovered()`；`OnHoverEvent` 默认为空操作。目标变化时，旧目标接收 `OnHoverEvent(false)`，新的命中目标接收 `OnHoverEvent(true)`。被捕获的移动和非零指针从不触发悬停。隐藏/分离/销毁/卸载会清除悬停，并在对象存活时投递离开事件；仅当处理函数推进了代数时，该移动才算被处理。
5. **合并与键盘：** `Application` 在每次事件排空期间合并连续的同一指针移动；另一指针的移动、按下/抬起、按键或尺寸变化会先冲刷待处理移动。按键事件只发给已聚焦的组件。

按指针状态以 `PointerEvent::pointer_id` 为键。**0 表示鼠标**；平台适配器目前只发出 0，而测试和嵌入方可以使用不同的 id。抬起、新的按下、被捕获子树的分离/隐藏/销毁或卸载都会结束捕获。`OnPointerCancel(const PointerEvent&)` 默认转发给旧版 `OnPointerCancel()`，除非跟踪的按压属于另一个指针；`Button`、`TextField` 和 `GestureDetector` 会忽略不属于自己跟踪指针的取消。

## 状态层 {#state-layer}

`StatefulWidget` 拥有一个 `State<W>`，并在 `SetState` 时重建；`StatelessWidget` 没有 State。二者都派生自 `BuildableWidget`，后者拥有并协调构建出的子节点。

| 类型 | 单子节点入口 | 列表入口 |
| --- | --- | --- |
| `State<W>`（`StatefulWidget`） | `Build()` | `BuildChildren()` |
| `StatelessWidget` | `Build()` | `BuildChildren()` |
| `BuildableWidget` 子类 | `BuildWidget()` | `BuildWidgets()` |

列表入口优先；默认实现会包装单入口。`State<W>` 子类覆盖 `Build()`/`BuildChildren()`，并在修改字段后调用 `SetState()`；其 `StatefulWidget` 在 `CreateState()` 中返回它。

- **挂载：** `CreateState()` 在共享所有权建立后运行；组件关联 State，调用 `InitState()`，然后构建一次。`StateObject()`（挂载前为 null）暴露命令；`State<W>::Widget()` 返回所属组件。
- **`SetState`：** 标记所属组件待重建；一次构建之前的调用会合并。在挂载前、卸载后或已分离时为空操作。`Build` 期间的 `SetState` 会推迟到下一轮构建。
- **构建轮次：** `WidgetTree::Build()` 运行排队的重建并返回数量；`Application` 在每个 tick 采样代数之前运行它。一轮最多运行 **1024 次构建**；其余保持排队。
- **卸载：** 运行 `Dispose()`，分离构建出的子节点，并销毁 State。重新挂载该组件会创建**全新的 State** 并调用 `InitState()`。
- **所有权：** 组件持有 `std::unique_ptr<StateBase>` 并拥有树节点；State 只持有非拥有型所有者指针。`StatelessWidget` 在挂载和 `MarkNeedsBuild()` 时构建；`BuildableWidget` 暴露 `BuiltChild()`、`BuiltChildren()` 和 `MarkNeedsBuild()`。

### Key、多子节点构建与保留子节点 {#keys-multi-child-builds-and-retained-children}

`Key` 为重建后的子节点提供稳定的兄弟身份。使用 `Options::WithKey(Key("row-3"))`、`WithKey("row-3")` / `WithKey(3)`、`Key::FromIndex(index)` 或 `SetKey`。Key 按值比较；**字符串与整数域互不相同**，且一个 Key 只需在同一个父节点的子节点之间唯一。带 Key 的重排和插入会保留 State、`TextField` 文本/光标、焦点和动画。

```cpp
auto BuildChildren() -> std::vector<std::shared_ptr<lume::Widget>> override {
  return {lume::TextField::Build(lume::Widget::Options().WithKey(lume::Key("name"))),
          lume::Button::Build(
              lume::Widget::Options().WithKey(lume::Key("save")).WithLabel("Save"))};
}
```

`ReconcileChildren(desired)` 接受新组件或现有子节点以进行重排。`nullptr`、自身、祖先节点、来自其他父节点的子节点和重复条目会被**拒绝并诊断**：计入 `InvalidChildAttempts()`，以限频 WARNING 说明原因，并在调试构建中抛出 `std::invalid_argument`；调试/release 语义由 `WidgetTree::BuildErrorsPropagate()` 区分。

| 子节点 | 匹配规则 |
| --- | --- |
| 带 Key | 复用 **`TypeId()` 相同且 Key 相等**的保留子节点；它可以移动。带 Key 与不带 Key 的子节点绝不互相匹配。 |
| 不带 Key | 若同一位置是未匹配的同 `TypeId()` 无 Key 子节点则优先复用；否则取第一个未匹配的同 `TypeId()` 无 Key 兄弟节点。 |
| 无匹配 | 新子节点挂载；未匹配的旧子节点卸载，销毁其 State 并清除路由。 |

复用会保留原对象：`UpdateFrom()` 只通过 setter 复制**非回调**配置，因此相等的值不会弄脏。回调绝不从临时壳复制：`OnUpdate()` 在保留组件上运行，默认采纳由 `Options` 提供的声明式 `on_click`（省略时清除）；通过 `SetOnClick`、构造函数或 `OnMount` 直接安装的回调仍属于存活实例，所以 `[this]` 永远指向存活对象。自定义组件重写 `OnUpdate()` 重绑自身回调，并与 `OnMount()` 配对首次安装。普通容器壳接管并协调子节点；`BuildableWidget` 保留自己的子节点，并拒绝匹配壳上附带的子节点（计数、警告、调试抛出），不再静默丢弃。`Text`、`Button`、`TextField` 和 `GestureDetector` 实现了 `UpdateFrom`；保留的 `TextField` 会保留文本/光标，除非其已配置的初始文本发生变化。从 `Build()`/`SetBuiltChild()` 返回**同一节点**会让它保持挂载。

**重复的兄弟 Key 会在修改树之前抛出 `std::invalid_argument`**，无论在目标列表中还是现有子节点中；`AddChild` 和 `SetKey` 执行相同规则。抛出异常的 Build 会从 `WidgetTree::Build` 向外传播；旧子节点保持不变，该组件重新入队。release 构建会在顶层 `WidgetTree::Mount()`/`Build()` 捕获构建错误，把首个诊断锁存到 `BuildFailed()`、`BuildErrors()`、`BuildError()`，记录 ERROR，停止该轮并把组件留在队列；`Application::Run` 绘制错误条并返回非零，而不是终止进程。之后成功的完整一轮或 `Unmount()` 清除锁存。`PaintErrorBar()` 与 `BuildErrorsPropagate()` 是公开接口，供测试和错误 UI 使用。

**`TypeId()` 是不依赖 RTTI 的身份。** 默认返回 `TypeTag<Widget>()`；所有内置组件都以 `TypeTag<Self>()` 重写。自定义子类也必须重写 `TypeId()`，否则会共享最近基类的标签。`IsBuildable()` 是构建壳契约的虚谓词（基类为 false，`BuildableWidget` 及其 stateful/stateless 子类为 true）。

## TextField 选区、IME 预编辑与滚动 {#textfield-selection-ime-preedit-and-scrolling}

`TextField` 是单行的；选区偏移是位于码点边界、区间 `[start, end)` 内的 **UTF-8 字节偏移**。`GetSelection()` 返回有序的 `TextSelection{start, end}`；`Cursor()` 是移动的焦点端，`SelectionAnchor()` 是固定端。`SelectAll()`、`ClearSelection()`（折叠到光标处）和 `SetSelection(start, end)`（钳制、向下对齐到码点、规范化、清除预编辑）是编程入口；选区变化会标记绘制为脏。

- **按键：** Shift+左/右从锚点扩展选区；单独左/右折叠到选区边缘；**Ctrl+A** 全选。输入、IME 提交和 Backspace/Delete 会替换或删除选区，否则插入或删除一个码点。**Enter** 调用 `on_submit`；**Escape** 调用 `ReleaseFocus()`。目前尚不支持 Home/End、按词移动、剪贴板、撤销/重做或多行编辑。
- **鼠标：** 按下会把光标放到最近的边界，锚定新选区并请求焦点；**被捕获的拖动**从这里移动焦点端，即使拖到字段外也会钳制。一个字段一次只跟踪一次拖动；另一指针的按下会被消费而不打断它；即使在字段外，抬起也会被消费。
- `on_changed` / `on_submit` 接收的是 `std::string_view`，指向调用前取得的**自有快照**，仅在该次调用期间有效；要保留就复制它。回调可以调用 `SetText` 并仍读取其参数。`SetText` 总是调用 `on_changed`，把光标/选区移到末尾并清除预编辑；仅当文本变化时标记布局为脏，否则仅当光标、选区或预编辑变化时标记绘制为脏。

::: tip TextField 回调参数的生命周期
`on_changed` / `on_submit` 的 `std::string_view` 指向调用前取得的**自有快照**，只在本次调用期间有效；需要跨调用保留时请复制为 `std::string`。回调内调用 `SetText` 是安全的，当前参数仍然可读。
:::

**IME 预编辑：** `SetPreedit(text)` 在光标处以强调色内联绘制带下划线的组合文本，不改变 `Text()`；`Preedit()` 读取它。`CommitPreedit()` 将其插入选区（替换选区），推进光标，清除预编辑，标记布局为脏，并触发一次 `on_changed`。`ClearPreedit()` 取消而不通知。`KeyEvent` 的 `kPreedit` / `kCommit` 配合 `KeyEvent::text` 驱动同一状态（非空的 `kCommit` 先设置再提交）。Win32 映射 `WM_IME_COMPOSITION`（`GCS_COMPSTR`/`GCS_RESULTSTR`）和 `WM_IME_ENDCOMPOSITION`；**X11 XIM 和 macOS marked text 尚未接入。**

::: warning IME 与编辑能力限制
Win32 已映射 `WM_IME_COMPOSITION`（`GCS_COMPSTR`/`GCS_RESULTSTR`）和 `WM_IME_ENDCOMPOSITION`；**X11 XIM 与 macOS marked text 尚未接入**。`TextField` 是单行字段，目前不支持 Home/End、按词移动、剪贴板、撤销/重做或多行编辑。
:::

**水平滚动：** 文本、选区、预编辑和光标在 `Save` / `ClipRect(ContentBounds())` / `Restore` 内绘制，并偏移 `-ScrollOffset()`；偏移跟随光标，并钳制到 `[0, max(0, ContentWidth() - visible)]`。`ContentBounds()` 是内部文本区域；`ScrollOffset()` 返回滚动偏移，`CaretX()` 返回光标的绝对 x，`CursorAtX(x)` 返回组件空间 x 对应的最近边界。

## 无障碍语义 {#accessibility-semantics}

`SemanticRole` 取值为 `kNone`、`kGeneric`、`kButton`、`kText`、`kTextField`、`kGroup` 之一。`SemanticAction`（位掩码，`HasSemanticAction`）：`kTap`、`kFocus`、`kSetText`、`kHover`、`kDrag`。`SemanticFlag`（位掩码，`HasSemanticFlag`）：`kFocusable`、`kFocused`、`kDisabled`、`kSelected`、`kChecked`、`kHovered`。

通过 `SetSemanticLabel`、`SetSemanticRole`、`SetSemanticActions` 和 `SetSemanticFlags`（或对应的 `Options`）进行配置。语义是**仅拉取式**：setter 从不标记为脏；语义从不影响布局、命中测试或绘制。空标签回退到自然标签。动作与派生的默认值合并（可点击则为 `kTap`，可聚焦则为 `kFocus`）；标志与树派生的 `kFocusable`、`kFocused`、`kHovered` 以及组件提供的 `kSelected`、`kChecked`、`kDisabled` 合并。**`kNone` 会排除该组件及其子树。**

内置默认值：`Text`（`kText`，内容）、`Button`（`kButton`，标签，启用时为 `kTap`，无 `on_click` 时为 `kDisabled`）、`TextField`（`kTextField`，placeholder 标签/提示，文本值，`kTap`/`kSetText` 加焦点）、`GestureDetector`（有 `on_tap` 时为 `kTap`，有任意拖动回调时为 `kDrag`）。

`WidgetTree::Semantics()` 返回已挂载可见树的**扁平前序快照**：每个节点包含角色、标签、值、提示、边界、动作、标志、一个非拥有型 `widget`，以及指向 `SemanticsSnapshot::nodes` 的子节点索引（`Empty()`、`Find(widget)`）。外部线程调用返回空快照并计一次违规。操作系统屏幕阅读器桥接（UIA/AT-SPI/NSAccessibility）、动作分发和原生树同步**尚未实现**。

::: info 无障碍语义的边界
语义是**仅拉取式**的：setter 不会标记布局或绘制为脏，语义也不参与布局、命中测试或绘制。**`kNone` 会排除组件及其子树**；外部线程调用 `Semantics()` 返回空快照并计一次违规。OS 屏幕阅读器桥接（UIA/AT-SPI/NSAccessibility）、动作分发和原生树同步**尚未实现**。
:::

## 文本与字体 {#text-and-fonts}

`FontMetrics`（FreeType，`lume.text`）在 CPU 侧进行单行测量，返回以逻辑 DIP 为单位的 `TextMetrics{width, height, ascent}`（`TopTextBaseline` 和 `CenteredTextBaseline` 是共享辅助函数）。测量**与嵌入方的 Tgfx 模型保持一致**：每个码点一个字形步进（advance），**不做字距调整或连字替换**，未映射码点使用字号的一半，并采用请求的浮点字号。换行与多行绘制已列入计划。

- 空路径选择窗口的默认字体（`Button`/`TextField` 使用它；只有 `Text` 暴露 `SetFontPath`/`WithFontPath` 和 `font_path`）。显式路径按需加载，**绝不改变默认字体**；失败时回退到默认字体或确定性的度量值。`Application::Run` 加载一次 `Config::font_path`，若没有字体加载成功则记录警告。
- `FontMetrics` 度量缓存：**4096 项、键 128 KiB、每条文本 4096 字节**；采用带少量 ghost 历史的双代考察/受保护（probation/protected）策略；增量淘汰保留热点项；超大的文本段绕过缓存。
- **`Text` 逐组件缓存：** 每个 `Text` 按（文本、字号、字体路径）加当前 `FontMetrics::Generation()` 保存上一个 `TextMetrics`。布局测量与绘制复用它，未变的 `Text` 不会每帧调用 `FontMetrics::Measure` 或哈希字符串。`SetText`、`SetFontSize`、`SetFontPath` 只在真实变化时失效；`SetColor` 不影响；`UpdateFrom` 通过这些 setter 刷新。默认字体变化由下一次测量或绘制的 generation 检查惰性发现。`MetricsCacheHits()` 与 `MetricsCacheMisses()` 是累计计数。
- 嵌入方缓存：每个**请求路径缓存一个 typeface，包括失败项**；shaped blob 以解析后的 typeface 键、字号和文本为键，上限为 **256 项、键 128 KiB、每个文本段 4096 字节**，采用双代淘汰；过长的文本段会被 shaping 但不保留。两者在窗口关闭时清空。

字号为**逻辑 DIP**；有效字号是有限值且位于 `[1, 4096]` 内。无效字号在布局中使用确定性的回退度量，被嵌入方跳过，且不进入缓存。`Text` 上的 `SetFontSize` 标记布局为脏；在 `Button`/`TextField` 上，固定高度使其只影响绘制（`TextField` 会重置光标缓存）。重复设置相同字号为空操作。见 [architecture.md](./architecture.md#13-text-and-fonts)。

## 脏标记语义 {#dirty-semantics}

在已挂载的组件上，每个影响绘制的修改都会推进其所在树的 `Generation()`；`GlobalSceneGeneration()` 是随之递增的**线程局部兼容纪元**。当 `WidgetTree::Build()` 之后的代数未变，且没有帧、动画或协程请求绘制时，`Application` 跳过绘制（见 [architecture.md](./architecture.md#7-frame-pipeline)）。Setter 是幂等的：相等的值不会标记为脏；样式 NaN 视为相等；`SetOpacity` 和 `SetCornerRadius` 在钳制后比较；`SetAlignSelf` 首次调用时总是生效，因为 Taitank 的 `FLEX_ALIGN_AUTO` 默认值未公开。

| 修改 | 相等或无变化 | 已变化 |
| --- | --- | --- |
| 基础样式 setter | 空操作 | 更新 Taitank 并标记布局为脏 |
| `SetBackground`、`SetOpacity`、`SetClipToBounds` | 空操作 | 标记绘制为脏（不透明度钳制） |
| `SetVisible`、`SetFocusable` | 空操作 | 标记布局为脏（隐藏会清除路由、保留 State）；`SetFocusable` 仅在禁用释放焦点时标记为脏 |
| `SetOnClick`、`SetOnHover`、`SetOnChanged`、`SetOnSubmit`、`GestureDetector` 回调/阈值 setter | 替换回调或值 | 不标记为脏 |
| `SetKey`、语义 setter | 替换元数据 | 不标记为脏（重复 Key 抛出异常） |
| `RequestFocus`、`ReleaseFocus`、`ClearFocus` | 空操作 | 焦点变化时标记绘制为脏 |
| `AddChild`、`RemoveChild` | 被忽略或不存在 | 标记布局为脏；移除会清除路由并卸载 |
| `Text::SetText`/`SetFontPath`/`SetFontSize`；`SetColor` | 空操作 | 标记布局为脏；`SetColor` 标记绘制为脏 |
| `Button::SetLabel`；`SetTextColor`/`SetCornerRadius`/`SetFontSize` | 空操作 | 标记布局为脏；标记绘制为脏 |
| `TextField::SetPlaceholder`、`SetFontSize` | 空操作 | 标记布局为脏；标记绘制为脏并重置光标缓存 |
| `TextField::SetText` | 总是调用 `on_changed` | 文本变化时标记布局为脏；否则在光标、选区或预编辑变化时标记绘制为脏 |
| `TextField::SetSelection`、`SelectAll`、`ClearSelection`、`SetPreedit`、`ClearPreedit` | 空操作 | 标记绘制为脏 |
| `TextField::CommitPreedit` | 预编辑为空：空操作 | 标记布局为脏并触发一次 `on_changed` |
| `ScrollView::SetScrollOffset`, `ScrollBy` | 非有限值或钳制后相等：空操作 | 标记布局为脏；子节点绝对边界按新偏移平移 |
| `ScrollView::SetDragThreshold` | 负值/非有限值被忽略 | 不标记为脏 |

- `MarkNeedsLayout` 将 Taitank 节点标记为脏，设置布局标志，推进代数，并通过 `ParentRaw()` 传播到根节点。视口未变的干净树走 **O(1) 的 `Widget::Layout` 快速路径**；否则 Taitank 缓存布局从根运行，Lume 只转换到达的像素网格子树（`LayoutNode::LastLayoutStats()` 报告 `recomputed`、`converted`、`skipped_subtrees`），`UpdateBounds` 跳过干净子树（`Widget::LastLayoutStats()` 报告 `visited`、`skipped_subtrees`）。`ScrollView` 通过 `ChildContentOffset()`/`BeforeChildrenLayout()` 让平移后的子节点参与同一刷新。`LayoutNode::InsertChild` 返回 `bool`，拒绝越界索引、已测量父节点、重复项和环；见 [architecture.md](./architecture.md#11-layout)。
- `PaintTree` 跳过不可见和视口外的组件。`SetClipToBounds(true)` 用 `Save` / `ClipRect(Bounds())` / `Restore` 包裹绘制和后代；嵌套裁剪取交集，完全被裁剪的子树会被跳过。透明背景不发出任何命令；不透明度缩放 alpha。按下的 `Button` 和聚焦的 `TextField` 状态会标记绘制为脏。`PaintContext` 记录有界的 `Frame` 和文本 arena；见 [architecture.md](./architecture.md#10-render-command-stream)。
- `Application` 的 `FrameGovernor` 在首帧、被请求的帧（输入、尺寸变化、显式请求）、动画推进、协程恢复或代数变化时绘制；`Application` 在绘制前将根节点尺寸设为视口。隐藏会让 State 保持挂载；移除或卸载会销毁它。测试在挂载后调用 `root->Layout(width, height)`；等宽单元格使用 `SetFlexBasis(0.0F)`。

## 坐标与高 DPI 显示 {#coordinates-and-high-dpi-displays}

组件几何、分发的指针坐标和字号都是**逻辑 DIP**（96 DPI 单位）；样式 setter、`Bounds()`、命中测试和 `font_size` 共用这一单位。

在 Windows（每显示器 DPI 感知 v2）上，`Config::window_width/height` 是逻辑值，缩放来自 `GetDpiForWindow()/96`；1280x720 在 150% 下会打开 1920x1080 的物理客户区。原始指针会转换为逻辑 DIP；`WM_DPICHANGED` 更新缩放、建议矩形、重新布局和重绘；`BeginFrame` 缩放画布，使记录保持逻辑坐标。X11 和当前 macOS 适配器报告 **1.0**（Retina 缩放是后续工作）。`Application::DpiScale()` 是只读遥测或资产输入。

`tests/test_coordinate_units.cpp` 覆盖 1.0 下的逻辑布局与命中测试，`tests/test_dpi_scaling.cpp` 通过 fake-platform 接缝覆盖 1.0、1.5 和 2.0（见 [architecture.md](./architecture.md#coordinate-units-and-dpi)）。

::: warning 平台 DPI 支持范围
只有 Windows 适配器实现了按显示器 DPI 缩放（**每显示器 DPI 感知 v2**，缩放为 `GetDpiForWindow()/96`）。X11 和当前 macOS 适配器报告 **1.0**，Retina 缩放是后续工作；`Application::DpiScale()` 是只读遥测或资产输入，不能用来修改缩放。
:::

## 子类化与注册表 {#subclassing-and-the-registry}

组件子类在其构造函数中添加子节点，并可覆盖 `Paint`、`OnPointerEvent`、`OnKeyEvent`、`HitTestSelf`、`UpdateFrom`、`OnUpdate`、`CollectSemantics`、`TypeId` 或挂载钩子。自定义类型必须重写 `TypeId()` 返回 `TypeTag<Self>()`，避免协调混淆类型。`UpdateFrom` 只复制配置；在 `OnUpdate`/`OnMount` 中重绑 `[this]` 回调。会移除组件的回调必须对回调做快照，用 `weak_from_this().lock()` 固定对象，且返回后不再访问成员；`OnMount`/`OnUnmount` 必须幂等。布局容器可覆盖 `ChildContentOffset()` 与 `BeforeChildrenLayout()`（例如 `ScrollView`）；`ChildLayoutRect(child)` 返回未平移的 Taitank 矩形。

通过 `WidgetRegistry::Instance().Register("Badge", [] { return std::make_shared<Badge>("new"); })` 注册创建函数，并用 `Create("Badge")` 创建。`Create`/`Contains` 使用异质查找（不产生临时 `string`）。`Register` 会覆盖；`RegisterIfAbsent` 保留已有项。`RegisterDefaultWidgets()` 通过 `RegisterIfAbsent` 注册 `Widget`、`Row`、`Column`、`Text`、`Button`、`TextField`、`Spacer` 和 `ScrollView`；`lume.widget.defaults` 重新导出所有组件并声明它。
