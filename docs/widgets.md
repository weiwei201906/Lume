# Widgets

A Lume widget owns one Taitank layout node and zero or more children; a
`WidgetTree` owns input routing, focus, capture, and lifecycle for one mounted
root. This page is the API and behavior contract. Children are owned with
`shared_ptr` and hold a `weak_ptr` parent plus a non-owning `ParentRaw()`, so
trees have no cycles. A widget belongs to **at most one `WidgetTree`**; a tree
belongs to the **thread that constructs it** (the UI thread), where focus, hover,
click targets, capture, and paint generation are **per tree**. Wrong-thread
public calls are rejected and counted in `WidgetTree::ThreadViolations()`.
Widgets are mutable nodes built through `Widget::Options` and typed `Build()`
factories; the state layer adds `StatefulWidget`, `StatelessWidget`, and `State<W>`
(see [architecture.md](architecture.md#6-ownership-and-lifetime)).

## Widget base

`lume.widget` exports `Widget`, `Widget::Options`, `WidgetTree`, the state layer,
`WidgetRegistry`, and accessibility types.

| Group | API |
| --- | --- |
| Tree, layout, dispatch | `AddChild`, `RemoveChild`, `AdoptTree`, `Tree`, `Children`, `Parent`, `ParentRaw`, `Bounds`, `Layout`, `PaintTree`, `HitTest` |
| Layout style | `SetWidth`, `SetHeight`, `SetMinWidth`, `SetMaxWidth`, `SetMinHeight`, `SetMaxHeight`, `SetFlexGrow`, `SetFlexShrink`, `SetFlexBasis`, `SetPadding`, `SetMargin`, `SetFlexDirection`, `SetFlexWrap`, `SetJustifyContent`, `SetAlignItems`, `SetAlignSelf`, `SetVisible` |
| Paint, focus, input | `SetBackground`, `SetOpacity`, `SetClipToBounds`, `SetFocusable`, `SetOnClick`, `RequestFocus`, `ReleaseFocus`, `ClearFocus`, `Focused`, `IsFocused`, `SetClickTarget`, `ClickTarget`, `OnPointerEvent`, `OnPointerCancel`, `OnHoverEvent`, `OnKeyEvent` |
| Identity and build | `SetKey`, `TypeId`, `TypeTag<T>`, `IsBuildable`, `SetSemanticLabel`, `SetSemanticRole`, `SetSemanticActions`, `SetSemanticFlags`, `Apply`, `Options`, `Options::Build`, `ReconcileChildren`, `HasOnClick`, `ClipToBounds`, `InvalidChildAttempts`, `InvalidChildWarnings` |

- **`AddChild`** ignores null, self, an ancestor, and an existing child; a child
  with another parent is reparented. Inserting under a measured leaf (e.g. `Text`)
  is ignored. A duplicate sibling `Key` throws `std::invalid_argument`
  before any change. **`RemoveChild`** detaches and unmounts the subtree,
  disposing its State. `AdoptTree(tree)` associates a subtree (`nullptr` detaches).
- Layout style setters update Taitank and dirty layout; **re-setting an equal
  value is a no-op** (NaN equals NaN). `SetBackground`, `SetOpacity` (clamped to
  `[0, 1]`), and `SetClipToBounds` are paint-only; clipping is opt-in, and
  `Button` enables it by default. `SetVisible(false)` clears subtree focus, hover,
  click targets, and captures **without unmounting State**.
- `SetFocusable(false)` releases focus. `RequestFocus` is refused for
  non-focusable widgets; `ReleaseFocus` clears only this widget's focus;
  `ClearFocus` clears the tree's. Focus changes dirty paint; `SetOnClick`,
  `SetKey`, and semantic setters never dirty.
- Static helpers (`ClearFocus`, `Focused`, `IsFocused`, `SetClickTarget`,
  `ClickTarget`) search trees on the **calling thread**, then a **thread-local
  detached slot**; prefer `WidgetTree` methods.

## Concrete widgets

| Module | Widget | Key API |
| --- | --- | --- |
| `lume.widget.row` / `.column` | `Row`, `Column` | `Build(Options)`; constructor sets flex row/column |
| `lume.widget.text` | `Text` | `SetText`, `SetColor`, `SetFontPath`, `SetFontSize`, `Value`, `Build` |
| `lume.widget.button` | `Button` | `SetLabel`, `SetTextColor`, `SetCornerRadius`, `SetFontSize`, `SetOnHover`, `IsHovered`, `Build` |
| `lume.widget.text_field` | `TextField` | `SetText`, `SetPlaceholder`, `SetFontSize`, `SetOnChanged`, `SetOnSubmit`, selection/preedit/scroll API, `Text`, `Build` |
| `lume.widget.spacer` | `Spacer` | `Build(Options)`; constructor sets `flex-grow: 1` |
| `lume.widget.scroll_view` | `ScrollView` | `SetChild`, `Child`, `SetScrollOffset`, `ScrollBy`, `ScrollOffset`, `ContentHeight`, `MaxScrollOffset`, `SetDragThreshold`, `Build`; see [ScrollView](#scrollview) |
| `lume.gesture` | `GestureDetector` | `SetChild`, `SetDragThreshold`, `SetOnTap`, `SetOnDragStart`, `SetOnDragUpdate`, `SetOnDragEnd` |

```cpp
Text(std::string text, float font_size = 18.0F, Color color = Color::FromRgba8(235, 238, 245),
     std::string font_path = {});
Button(std::string label = "Button", std::function<void()> on_click = nullptr);
TextField(std::string placeholder = "", float font_size = 16.0F);
```

- `Text` is a measured leaf; adding children is ignored. `SetText`, `SetFontPath`,
  and `SetFontSize` dirty layout; `SetColor` dirties paint.
- `Button` starts at height 44, padding 12, corner radius 8, font size 16, and
  **clips by default** (`SetClipToBounds(true)`). `SetLabel` dirties layout;
  `SetTextColor`, `SetCornerRadius` (negative clamps to 0), and `SetFontSize`
  dirty paint. Setting `on_click` makes a `Button` **enabled**: it is
  hit-testable, consumes down/up, paints pressed and hover states, and fires
  `on_click` on an inside release. **Clearing it disables** the `Button`: hit
  testing skips it so a clickable ancestor or earlier sibling receives the
  gesture; it never captures or consumes down/up. `SetOnHover` gets enter/leave
  without affecting hit testing; `IsHovered()` reports enabled hover.
- `TextField` starts at height 44, padding 12, focusable, with role `kTextField`.
  `SetPlaceholder` dirties layout; `SetFontSize` dirties paint and resets the
  caret width cache; `SetText` always notifies.
- `GestureDetector` tracks one pointer at a time. `SetChild` replaces its single
  child and dirties layout; `SetDragThreshold` clamps to non-negative (default 6)
  and, like callback setters, does not dirty. Cancel resets tracking without callbacks.

## ScrollView

`ScrollView` is a vertical scroll container. Its Taitank node is a column with
`Overflow::kScroll`, so children are measured without the viewport's main-axis
height bound and keep their natural heights while the viewport keeps its
definite height. It clips to its own bounds and shifts every child's absolute
bounds by `-ScrollOffset()`, which makes paint, semantics, and hit testing agree
without a separate transform step.

| API | Contract |
| --- | --- |
| `Build(Options)` | Applies the base options, then attaches `Options::children` as scrollable content (like `Column::Build`). |
| `SetChild(child)`, `Child()` | Replaces all children with one content widget (or clears with `nullptr`); `Child()` returns the first child. |
| `SetScrollOffset(offset)`, `ScrollBy(delta)`, `ScrollOffset()` | Programmatic vertical offset in logical DIPs. A non-finite value is ignored; the result clamps to `[0, MaxScrollOffset()]`; a changed value marks layout dirty so shifted bounds follow. |
| `ContentHeight()`, `MaxScrollOffset()` | Laid-out content height (max child bottom) and `max(0, ContentHeight() - Bounds().Height())`. |
| `SetDragThreshold(threshold)` | Drag threshold in DIPs (default **6**); negative/non-finite values are ignored. |
| `TypeId()` | `TypeTag<ScrollView>()`; registered by `RegisterDefaultWidgets()`. |

- **Layout:** the viewport keeps its own height; a single content `Column`
  taller than the viewport is laid out at its full natural height. A changed
  offset dirties layout (not Taitank's relative geometry) and the next
  `Widget::Layout` shifts the content and all descendants; `ContentHeight()` and
  `MaxScrollOffset()` read the Taitank layout rectangles.
- **Clamp after reflow:** `BeforeChildrenLayout()` clamps the offset after a new
  content or viewport height is known, before the children's bounds are
  recomputed. Hiding/removing rows or resizing the viewport can therefore reduce
  the offset automatically.
- **Paint:** the ScrollView clips its subtree (`Save`/`ClipRect`/`Restore` over
  its bounds) and paints children at their shifted bounds; parts outside the
  viewport are clipped by the renderer and fully off-viewport children are
  skipped.
- **Hit testing:** `HitTest` checks the viewport and the shifted child bounds, so
  a point that hit row 0 before scrolling hits the row now under it. Points
  outside the viewport hit nothing even when shifted content bounds extend
  below it.
- **Drag:** a press on content is tracked for one pointer. Once vertical motion
  passes the drag threshold, the pending click target for that pointer is
  cleared (without releasing capture), further motion scrolls by the pointer
  delta, and up ends the gesture without clicking the child. A tap below the
  threshold still reaches the child normally. There is **no mouse-wheel event**
  yet; scrolling is programmatic or pointer-drag.

## Options and `Build()` factories

`Widget::Options` is a reusable value configuration; every `With...` method is `const` and returns a modified copy.

```cpp
auto base = lume::Widget::Options().WithPadding(12.0F);
auto title = lume::Text::Build(base.WithText("Settings").WithFontSize(22.0F));
auto action = lume::Button::Build(base.WithLabel("Save").WithOnClick([] {}));
auto root = lume::Column::Build(base.WithChildren(lume::Children(title, action)));
```

`base` is unchanged. `WithChildren` takes a vector of `shared_ptr<Widget>`;
`Children(...)` packs convertible arguments; reused options attach the **same
child nodes**. `Options::Build()` builds a plain `Widget`; typed factories merge
defaults, `Widget::Apply` (base fields), widget-specific fields, then children.

### Base options

| Option field | `With...` | Effect |
| --- | --- | --- |
| `key` | `WithKey` | sibling identity |
| `width`, `height`, `min_width`, `max_width`, `min_height`, `max_height` | `WithWidth`, `WithHeight`, `WithMinWidth`, `WithMaxWidth`, `WithMinHeight`, `WithMaxHeight` | explicit size and bounds |
| `flex_grow`, `flex_shrink`, `flex_basis` | `WithFlexGrow`, `WithFlexShrink`, `WithFlexBasis` | flex sizing |
| `padding`, `margin` | `WithPadding`, `WithMargin` | uniform spacing |
| `flex_direction`, `flex_wrap`, `justify_content`, `align_items`, `align_self` | `WithFlexDirection`, `WithFlexWrap`, `WithJustifyContent`, `WithAlignItems`, `WithAlignSelf` | container axes, wrap, alignment |
| `visible`, `focusable`, `clip_to_bounds`, `on_click` | `WithVisible`, `WithFocusable`, `WithClipToBounds`, `WithOnClick` | visibility, focus, paint clipping, click callback |
| `background`, `opacity` | `WithBackground`, `WithOpacity` | fill; opacity clamped to `[0, 1]` |
| `semantic_label`, `semantic_role`, `semantic_actions`, `semantic_flags` | `WithSemanticLabel`, `WithSemanticRole`, `WithSemanticActions`, `WithSemanticFlags` | accessibility metadata |

### Widget-specific options

A factory ignores widget-specific fields its widget does not have; base fields
always apply.

| Option field | `Text` | `Button` | `TextField` | `Row`/`Column`/`Spacer` | `Options::Build()` |
| --- | --- | --- | --- | --- | --- |
| `text`, `label`, `placeholder`, `font_path` | `text`, `font_path` | `label` | `text`, `placeholder` | ignored | ignored |
| `font_size` | measure and paint | paint | paint and caret | ignored | ignored |
| `text_color`, `corner_radius` | text color | text color, corner radius | ignored | ignored | ignored |
| `on_changed`, `on_submit` | ignored | ignored | callbacks | ignored | ignored |

`TextField::Build` sets the constructor placeholder and font size, applies base
options, then initial text, callbacks, and children. That initial text is the
field's **configured text** for keyed retention: a rebuilt field keeps its
current text/cursor unless the rebuilt configuration asks for different text.

## WidgetTree, focus, and pointer routing

`Application` owns one `WidgetTree` and mounts the root passed to `Run(root)`.
Tests and embedders mount a root, lay it out, and dispatch events directly:
`tree.Mount(root); root->Layout(width, height); tree.DispatchPointer(event);`.

| API | Contract |
| --- | --- |
| `Mount(root)`, `Unmount()`, `Root()`, `IsMounted()` | Adopt or detach the root subtree, repair `Parent()` links, and clear focus, hover, click targets, capture, and pending builds. `Unmount` keeps parent links inside the detached subtree. |
| `DispatchPointer(event)`, `DispatchKey(event)` | Production routing; return whether a widget handled the event. |
| `Build()`, `MarkNeedsBuild(widget)`, `PendingBuilds()` | One bounded rebuild pass (see [State layer](#state-layer)); schedule a mounted widget; queued rebuild count. |
| `RequestFocus`, `ClearFocus`, `Focused`, `IsFocused`, `SetClickTarget`, `ClickTarget`, `PointerCapture` | Focus and per-pointer routing. `RequestFocus` ignores null, non-focusable, and foreign widgets; no-argument click/capture forms address pointer 0. |
| `Hovered()`, `Semantics()`, `Generation()` | Hovered widget for the uncaptured mouse; accessibility snapshot; per-tree paint generation. |
| `OwnerThread()`, `IsOwnerThread()`, `ThreadViolations()` | UI-thread ownership and cumulative wrong-thread call count. |
| `BuildFailed()`, `BuildErrors()`, `BuildError()`, `PaintErrorBar()`, `InvalidChildAttempts()`, `InvalidChildWarnings()` | Release-build fail-closed build state and rejected-child diagnostics; `BuildErrorsPropagate()` says whether the current build rethrows instead of latching. |

### Pointer routing

1. **Down:** cancel the same-id in-flight gesture (delivering
   `OnPointerCancel(event)` up its captured chain), then hit-test the root.
   Hit testing skips invisible, out-of-bounds, and `HitTestSelf() == false`
   widgets (for example a callback-less `Button`); children stay eligible, and no
   hit leaves the event unhandled. Otherwise the hit widget becomes **that
   pointer's capture**, the nearest `HasOnClick()` widget in the pinned
   target-to-root chain becomes **that pointer's click target**, and the down
   bubbles until handled.
2. **Move and up:** delivered to that pointer's captured target and bubbled
   through the pinned chain. On up, that pointer's click target and capture are
   cleared, then `OnPointerCancel(const PointerEvent&)` runs on the chain after
   the up handlers. A detach or hide cancels the gesture first; no up reaches
   stale state.
3. **Clicks:** `Widget::OnPointerEvent` tracks one press per widget (ignoring a second
   pointer), sets pressed state and requests focus on down when focusable, and on up
   invokes `on_click` only when the press started here, this widget is that pointer's
   click target, and the point is inside `Bounds()`. The callback is snapshotted.
4. **Hover:** an uncaptured mouse (`pointer_id` 0) move updates `Hovered()`;
   `OnHoverEvent` is a no-op by default. On a target change the old target
   receives `OnHoverEvent(false)` and the new hit target `OnHoverEvent(true)`.
   Captured moves and non-zero pointers never hover. Hide/detach/destroy/unmount
   clears hover and delivers leave while alive; the move is handled only if a
   handler advanced the generation.
5. **Coalescing and keyboard:** `Application` coalesces consecutive same-pointer
   moves per event drain; another pointer's move, down/up, key, or resize flushes
   the pending move first. Key events go only to the focused widget.

Per-pointer state is keyed by `PointerEvent::pointer_id`. **0 is the mouse**;
platform adapters currently emit 0 only, while tests and embedders may use
distinct ids. Capture ends on up, a new down, detach/hide/destroy of the
captured subtree, or unmount. `OnPointerCancel(const PointerEvent&)` defaults to
forwarding to the legacy `OnPointerCancel()` unless the tracked press belongs to
another pointer; `Button`, `TextField`, and `GestureDetector` ignore cancels for
pointers they do not track.

## State layer

`StatefulWidget` owns a `State<W>` and rebuilds on `SetState`; `StatelessWidget`
has no State. Both derive from `BuildableWidget`, which owns and reconciles built children.

| Type | Single child entry | List entry |
| --- | --- | --- |
| `State<W>` (`StatefulWidget`) | `Build()` | `BuildChildren()` |
| `StatelessWidget` | `Build()` | `BuildChildren()` |
| `BuildableWidget` subclass | `BuildWidget()` | `BuildWidgets()` |

The list entry takes precedence; defaults wrap the single entry. A `State<W>`
subclass overrides `Build()`/`BuildChildren()` and calls `SetState()` after
mutating fields; its `StatefulWidget` returns it from `CreateState()`.

- **Mount:** `CreateState()` runs after shared ownership exists; the widget
  attaches the State, calls `InitState()`, then builds once. `StateObject()` (null
  before mount) exposes commands; `State<W>::Widget()` returns the owning widget.
- **`SetState`:** marks the owning widget for rebuild; calls before a pass
  coalesce. It is a no-op before mount, after unmount, or when detached. A
  `SetState` during `Build` is deferred to the next pass.
- **Build pass:** `WidgetTree::Build()` runs queued rebuilds and returns the
  count; `Application` runs it each tick before sampling the generation. One pass
  runs **at most 1024 builds**; the rest stay queued.
- **Unmount:** `Dispose()` runs, built children detach, and the State is
  destroyed. Reattaching the widget creates a **fresh State** with `InitState()`.
- **Ownership:** the widget holds `std::unique_ptr<StateBase>` and owns the tree
  node; the State holds only a non-owning owner pointer. `StatelessWidget` builds
  on mount and `MarkNeedsBuild()`; `BuildableWidget` exposes `BuiltChild()`,
  `BuiltChildren()`, and `MarkNeedsBuild()`.

### Keys, multi-child builds, and retained children

`Key` gives a rebuilt child a stable sibling identity. Use
`Options::WithKey(Key("row-3"))`, `WithKey("row-3")` / `WithKey(3)`,
`Key::FromIndex(index)`, or `SetKey`. Keys compare by value; **string and integer
domains are distinct**, and a key only needs to be unique among one parent's
children. Keyed reorders and insertions preserve State, `TextField` text/cursor,
focus, and animations.

```cpp
auto BuildChildren() -> std::vector<std::shared_ptr<lume::Widget>> override {
  return {lume::TextField::Build(lume::Widget::Options().WithKey(lume::Key("name"))),
          lume::Button::Build(
              lume::Widget::Options().WithKey(lume::Key("save")).WithLabel("Save"))};
}
```

`ReconcileChildren(desired)` accepts fresh widgets or existing children for
reordering. Null, self, ancestor, foreign-parent, and duplicate entries are
**rejected and diagnosed**: they are counted in `InvalidChildAttempts()`, emit a
rate-limited WARNING naming the reasons, and throw `std::invalid_argument` in
debug builds. Debug/release is selected by `WidgetTree::BuildErrorsPropagate()`.

| Child | Match rule |
| --- | --- |
| Keyed | Reuse the retained child with the **same `TypeId()` and equal key**; it may move. Keyed and unkeyed children never match. |
| Unkeyed | Prefer the same position if it holds an unmatched unkeyed child of the same `TypeId()`; otherwise take the first unmatched unkeyed same-`TypeId()` sibling. |
| No match | The fresh child mounts; an unmatched old child unmounts, disposing its State and clearing routing. |

Reuse keeps the retained object: `UpdateFrom()` copies base and widget-specific
**non-callback** configuration through setters, so equal values stay clean.
Callbacks are never copied from a fresh shell: `OnUpdate()` runs on the retained
widget after `UpdateFrom()`. The base implementation adopts a declarative
`on_click` from `Options` (and clears an omitted declarative one); callbacks set
directly with `SetOnClick`, in a constructor, or in `OnMount` stay with the
retained instance so `[this]` always refers to the live object. Custom widgets
override `OnUpdate()` to rewire their own callbacks and pair it with `OnMount()`
for initial wiring. Plain container shells adopt and reconcile children;
`BuildableWidget` keeps its own and rejects a matched shell that carries
attached children (counted, warned, debug-throws) instead of silently discarding
them. `Text`, `Button`, `TextField`, and `GestureDetector` implement
`UpdateFrom`; a retained `TextField` keeps text/cursor unless its configured
initial text changed. Returning the **same node** from `Build()`/`SetBuiltChild()`
keeps it mounted.

**Duplicate sibling keys throw `std::invalid_argument`** before the tree is
modified, in the desired list or among existing children; `AddChild` and `SetKey`
enforce the same rule. A throwing Build propagates out of `WidgetTree::Build`;
old children stay intact and the widget is re-queued. In release builds the
top-level `WidgetTree::Mount()`/`Build()` catches build failures and latches the
first diagnostic (`BuildFailed()`, `BuildErrors()`, `BuildError()`), logs an
ERROR, stops that pass, and keeps the widget queued; `Application::Run` paints
the error bar and exits nonzero instead of terminating. Debug builds keep the
throw for developers. A later complete pass or `Unmount()` clears the latch;
`PaintErrorBar()` and `BuildErrorsPropagate()` are public for tests and error UI.

**`TypeId()` is the RTTI-free identity.** The default returns
`TypeTag<Widget>()`; every stock widget overrides it with `TypeTag<Self>()`.
A custom subclass must override `TypeId()` too, otherwise it shares its nearest
base's tag. `IsBuildable()` is the virtual predicate behind the buildable-shell
contract (the base is false; `BuildableWidget` and its stateful/stateless
subclasses are true).

## TextField selection, IME preedit, and scrolling

`TextField` is single-line; selection offsets are **UTF-8 byte offsets** in
`[start, end)` at code-point boundaries. `GetSelection()` returns an ordered
`TextSelection{start, end}`; `Cursor()` is the moving focus end and
`SelectionAnchor()` the fixed end. `SelectAll()`, `ClearSelection()` (collapses
at the caret), and `SetSelection(start, end)` (clamp, snap down to code points,
normalize, clear preedit) are programmatic entry points; selection dirties paint.

- **Keys:** Shift+Left/Right extends from the anchor; plain Left/Right collapses
  to the selection edge; **Ctrl+A** selects all. Typing, IME commit, and
  Backspace/Delete replace or remove a selection, else insert or delete one code
  point. **Enter** invokes `on_submit`; **Escape** calls `ReleaseFocus()`. No
  Home/End, word motion, clipboard, undo/redo, or multi-line editing yet.
- **Mouse:** a press places the caret at the nearest boundary, anchors a new
  selection, and requests focus; a **captured drag** moves the focus end from it,
  clamping even outside the field. One field tracks one drag; another pointer's
  down is consumed without disturbing it; up is consumed even outside.
- `on_changed` / `on_submit` receive a `std::string_view` into an **owned
  snapshot** taken before the call, valid only for that invocation; copy it to
  keep it. A callback may call `SetText` and still read its argument. `SetText`
  always invokes `on_changed`, moves the caret/selection to the end, and clears
  preedit; layout dirties only if text changed, else paint only if caret,
  selection, or preedit changed.

**IME preedit:** `SetPreedit(text)` paints a composition inline at the caret in
the accent color with an underline without changing `Text()`; `Preedit()` reads
it. `CommitPreedit()` inserts it at the selection (replacing it), advances the
caret, clears preedit, dirties layout, and fires `on_changed` once.
`ClearPreedit()` cancels without notifying. `KeyEvent` `kPreedit` / `kCommit`
with `KeyEvent::text` drive the same state (a non-empty `kCommit` sets then
commits it). Win32 maps `WM_IME_COMPOSITION` (`GCS_COMPSTR`/`GCS_RESULTSTR`) and
`WM_IME_ENDCOMPOSITION`; **X11 XIM and macOS marked text are not wired yet.**

**Horizontal scrolling:** text, selection, preedit, and caret paint inside
`Save` / `ClipRect(ContentBounds())` / `Restore` and shift by `-ScrollOffset()`;
the offset follows the caret and clamps to `[0, max(0, ContentWidth() - visible)]`.
`ContentBounds()` is the inner text area; `ScrollOffset()`, `CaretX()` (absolute
caret x), and `CursorAtX(x)` (nearest boundary for a widget-space x) read it.

## Accessibility semantics

`SemanticRole` is one of `kNone`, `kGeneric`, `kButton`, `kText`, `kTextField`,
`kGroup`. `SemanticAction` (bitmask, `HasSemanticAction`): `kTap`, `kFocus`,
`kSetText`, `kHover`, `kDrag`. `SemanticFlag` (bitmask, `HasSemanticFlag`):
`kFocusable`, `kFocused`, `kDisabled`, `kSelected`, `kChecked`, `kHovered`.

Configure with `SetSemanticLabel`, `SetSemanticRole`, `SetSemanticActions`, and
`SetSemanticFlags` (or matching `Options`). Semantics are **pull-only**: setters
never dirty; semantics never affects layout, hit testing, or paint. An empty
label falls back to the natural label. Actions merge with derived defaults
(`kTap` if clickable, `kFocus` if focusable); flags merge with tree-derived
`kFocusable`, `kFocused`, `kHovered` plus widget-supplied `kSelected`, `kChecked`,
`kDisabled`. **`kNone` excludes the widget and its subtree.**

Stock defaults: `Text` (`kText`, content), `Button` (`kButton`, label, `kTap`
when enabled, `kDisabled` without `on_click`), `TextField` (`kTextField`,
placeholder label/hint, text value, `kTap`/`kSetText` plus focus),
`GestureDetector` (`kTap` if `on_tap`, `kDrag` if any drag callback).

`WidgetTree::Semantics()` returns a **flat pre-order snapshot** of the mounted
visible tree: per node role, label, value, hint, bounds, actions, flags, a
non-owning `widget`, and child indices into `SemanticsSnapshot::nodes` (`Empty()`,
`Find(widget)`). A foreign-thread call returns an empty snapshot and counts a
violation. The OS screen-reader bridge (UIA/AT-SPI/NSAccessibility), action
dispatch, and native tree sync are **not implemented**.

## Text and fonts

`FontMetrics` (FreeType, `lume.text`) does CPU-side single-line measurement and
returns `TextMetrics{width, height, ascent}` in logical DIPs (`TopTextBaseline`
and `CenteredTextBaseline` are shared helpers). Measurement **mirrors the
embedder's Tgfx model**: one glyph advance per code point, **no kerning or
ligature substitution**, half the font size for unmapped code points, and the
requested float size. Wrapping and multi-line paint are planned.

- An empty path selects the window's default face (`Button`/`TextField` use it;
  only `Text` exposes `SetFontPath`/`WithFontPath` and `font_path`). An explicit
  path loads on demand and **never changes the default face**; failures fall back
  to the default face or deterministic metrics. `Application::Run` loads
  `Config::font_path` once and logs a warning if no face loads.
- `FontMetrics` metrics cache: **4096 entries, 128 KiB key bytes, 4096 text bytes
  per entry**; two-generation probation/protected with a small ghost history;
  incremental eviction keeps hot entries; oversized runs bypass it.
- **`Text` per-widget cache:** each `Text` stores its last `TextMetrics` keyed
  by (text, font size, font path) and the current `FontMetrics::Generation()`.
  Layout measure and paint reuse it, so an unchanged `Text` does not call
  `FontMetrics::Measure` or hash its string on each frame. `SetText`,
  `SetFontSize`, and `SetFontPath` invalidate only on an actual change;
  `SetColor` does not. `UpdateFrom` goes through those setters. A new default face
  is detected lazily on the next measure or paint through the generation.
  `MetricsCacheHits()` and `MetricsCacheMisses()` are the cumulative counters.
- Embedder caches: one **typeface per requested path, including failures**;
  shaped blobs keyed by resolved typeface key, size, and text, bounded to
  **256 entries, 128 KiB key bytes, 4096 text bytes per run**, with two-generation
  eviction; long runs are shaped but not retained. Both clear on window close.

Font sizes are **logical DIPs**; valid sizes are finite and within `[1, 4096]`.
Invalid sizes use deterministic fallback metrics in layout, are skipped by the
embedder, and are not cached. `SetFontSize` dirties layout on `Text`; on
`Button`/`TextField` the fixed height makes it paint-only (`TextField` resets its
caret cache). Re-setting the same size is a no-op. See
[architecture.md](architecture.md#13-text-and-fonts).

## Dirty semantics

On a mounted widget, every paint-affecting mutation advances its tree's
`Generation()`; `GlobalSceneGeneration()` is a **thread-local compatibility
epoch** bumped with it. `Application` skips paint when the generation after
`WidgetTree::Build()` is unchanged and no frame, animation, or coroutine
requested one (see [architecture.md](architecture.md#7-frame-pipeline)). Setters
are idempotent: equal values do not dirty; style NaNs compare equal; `SetOpacity`
and `SetCornerRadius` compare after clamping; `SetAlignSelf` always applies on
its first call because Taitank's `FLEX_ALIGN_AUTO` default is not exposed.

| Mutation | Equal or no change | Changed |
| --- | --- | --- |
| Base style setters | no-op | Taitank update and layout dirty |
| `SetBackground`, `SetOpacity`, `SetClipToBounds` | no-op | paint dirty (opacity clamped) |
| `SetVisible`, `SetFocusable` | no-op | layout dirty (hiding clears routing, keeps State); `SetFocusable` dirties only when disabling releases focus |
| `SetOnClick`, `SetOnHover`, `SetOnChanged`, `SetOnSubmit`, `GestureDetector` callback/threshold setters | replaces callback or value | no dirty |
| `SetKey`, semantic setters | replaces metadata | no dirty (duplicate keys throw) |
| `RequestFocus`, `ReleaseFocus`, `ClearFocus` | no-op | paint dirty when focus changes |
| `AddChild`, `RemoveChild` | ignored or absent | layout dirty; removal clears routing and unmounts |
| `Text::SetText`/`SetFontPath`/`SetFontSize`; `SetColor` | no-op | layout dirty; `SetColor` paint dirty |
| `Button::SetLabel`; `SetTextColor`/`SetCornerRadius`/`SetFontSize` | no-op | layout dirty; paint dirty |
| `TextField::SetPlaceholder`, `SetFontSize` | no-op | layout dirty; paint dirty and caret cache reset |
| `TextField::SetText` | always calls `on_changed` | layout if text changed; else paint if caret, selection, or preedit changed |
| `TextField::SetSelection`, `SelectAll`, `ClearSelection`, `SetPreedit`, `ClearPreedit` | no-op | paint dirty |
| `TextField::CommitPreedit` | empty preedit: no-op | layout dirty and `on_changed` once |
| `ScrollView::SetScrollOffset`, `ScrollBy` | non-finite or clamped-equal value: no-op | layout dirty; children's absolute bounds shift by the new offset |
| `ScrollView::SetDragThreshold` | negative/non-finite ignored | no dirty |

- `MarkNeedsLayout` marks the Taitank node dirty, sets the layout flag, advances
  the generation, and propagates through `ParentRaw()` to the root. A clean tree
  with an unchanged viewport takes an **O(1) `Widget::Layout` fast path**;
  otherwise Taitank's cached layout runs from the root, Lume converts only the
  reached pixel-grid subtrees (`LayoutNode::LastLayoutStats()` reports
  `recomputed`, `converted`, and `skipped_subtrees`), and `UpdateBounds` skips
  clean subtrees (`Widget::LastLayoutStats()` reports `visited` and
  `skipped_subtrees`). `ScrollView` uses `ChildContentOffset()`/
  `BeforeChildrenLayout()` so its shifted children participate in the same
  bounds refresh.
  `LayoutNode::InsertChild` returns `bool` and rejects out-of-range indexes,
  measured parents, duplicates, and cycles; see
  [architecture.md](architecture.md#11-layout).
- `PaintTree` skips invisible and off-viewport widgets. `SetClipToBounds(true)`
  brackets paint and descendants with `Save` / `ClipRect(Bounds())` / `Restore`;
  nested clips intersect and fully clipped subtrees are skipped. A transparent
  background emits no command; opacity scales alpha. Pressed `Button` and focused
  `TextField` states dirty paint. `PaintContext` records a bounded `Frame` and
  text arena; see [architecture.md](architecture.md#10-render-command-stream).
- `Application`'s `FrameGovernor` paints on the first frame, requested frames
  (input, resize, explicit request), animation advance, coroutine resume, or
  generation change; `Application` sizes the root to the viewport before paint.
  Hiding keeps State mounted; removing or unmounting disposes it. Tests call
  `root->Layout(width, height)` after mounting; equal-width cells use `SetFlexBasis(0.0F)`.

## Coordinates and high-DPI displays

Widget geometry, dispatched pointer coordinates, and font sizes are **logical
DIPs** (96 DPI units); style setters, `Bounds()`, hit testing, and `font_size` share it.

On Windows (per-monitor DPI aware v2), `Config::window_width/height` are logical
and the scale comes from `GetDpiForWindow()/96`; 1280x720 at 150% opens a 1920x1080
physical client area. Raw pointers convert to logical DIPs; `WM_DPICHANGED`
updates scale, suggested rectangle, relayout, and repaint; `BeginFrame` scales the
canvas so records stay logical. X11 and the current macOS adapter report **1.0**
(Retina scaling is a follow-up). `Application::DpiScale()` is read-only telemetry
or asset input.

`tests/test_coordinate_units.cpp` covers logical layout and hit testing at 1.0 and `tests/test_dpi_scaling.cpp` covers 1.0, 1.5, and 2.0 via the fake-platform seam (see [architecture.md](architecture.md#coordinate-units-and-dpi)).

## Subclassing and the registry

A widget subclass adds children in its constructor and may override `Paint`,
`OnPointerEvent`, `OnKeyEvent`, `HitTestSelf`, `UpdateFrom`, `OnUpdate`,
`CollectSemantics`, `TypeId`, or the mount hooks. Custom types must override
`TypeId()` to return `TypeTag<Self>()` so reconciliation never confuses two
types. `UpdateFrom` copies configuration only; rewire `[this]` callbacks in
`OnUpdate`/`OnMount`. Removing callbacks must snapshot the callback, pin with
`weak_from_this().lock()`, and not touch members after the return;
`OnMount`/`OnUnmount` must be idempotent. Layout containers can override
`ChildContentOffset()` and `BeforeChildrenLayout()` (for example `ScrollView`);
`ChildLayoutRect(child)` returns a child's unshifted Taitank rectangle.

Register a creator with
`WidgetRegistry::Instance().Register("Badge", [] { return std::make_shared<Badge>("new"); })`
and create with `Create("Badge")`. `Create`/`Contains` use heterogeneous lookup
(no temporary string). `Register` overwrites; `RegisterIfAbsent` keeps.
`RegisterDefaultWidgets()` registers `Widget`, `Row`, `Column`, `Text`, `Button`,
`TextField`, `Spacer`, and `ScrollView` via `RegisterIfAbsent`;
`lume.widget.defaults` re-exports all widgets and declares it.
