# Widgets

A Lume widget owns one Taitank layout node and zero or more children. Children
are held with `std::shared_ptr`; the parent link is a `std::weak_ptr` (plus a
non-owning raw back-pointer for hot traversal), so the tree has no ownership
cycles. A `WidgetTree` owns input routing and lifecycle for one mounted root.
Widgets are mutable nodes; `Widget::Options` and the typed `Build()` factories
construct them fluently, and the thin state layer adds `StatefulWidget`,
`StatelessWidget`, and `State<W>`.

This page covers the v0.1.6 widget API. Implementation details and invariants
live in [architecture.md](architecture.md).

## The base class

```cpp
class Widget : public std::enable_shared_from_this<Widget> {
 public:
  struct Options;  // reusable value configuration, see below

  auto AddChild(std::shared_ptr<Widget> child) -> Widget&;
  auto RemoveChild(const std::shared_ptr<Widget>& child) -> Widget&;
  void AdoptTree(WidgetTree* tree = nullptr);
  auto Tree() const noexcept -> WidgetTree*;
  auto Children() const noexcept -> const std::vector<std::shared_ptr<Widget>>&;
  auto Parent() const noexcept -> std::shared_ptr<Widget>;
  auto ParentRaw() const noexcept -> Widget*;

  auto SetBackground(const Color& color) -> Widget&;
  auto SetOpacity(float opacity) -> Widget&;
  auto SetWidth(float width) -> Widget&;
  auto SetHeight(float height) -> Widget&;
  auto SetMinWidth(float width) -> Widget&;
  auto SetMaxWidth(float width) -> Widget&;
  auto SetMinHeight(float height) -> Widget&;
  auto SetMaxHeight(float height) -> Widget&;
  auto SetFlexGrow(float grow) -> Widget&;
  auto SetFlexShrink(float shrink) -> Widget&;
  auto SetFlexBasis(float basis) -> Widget&;
  auto SetPadding(float padding) -> Widget&;
  auto SetMargin(float margin) -> Widget&;
  auto SetFlexDirection(FlexDirection direction) -> Widget&;
  auto SetFlexWrap(FlexWrap wrap) -> Widget&;
  auto SetJustifyContent(JustifyContent justify) -> Widget&;
  auto SetAlignItems(AlignItems align) -> Widget&;
  auto SetAlignSelf(AlignItems align) -> Widget&;
  auto SetVisible(bool visible) -> Widget&;
  auto SetFocusable(bool focusable) -> Widget&;
  auto SetOnClick(std::function<void()> callback) -> Widget&;
  auto Apply(const Options& options) -> Widget&;

  void Layout(float width, float height);
  void PaintTree(PaintContext& context) const;
  auto HitTest(const Point& point) -> std::shared_ptr<Widget>;
  virtual auto OnPointerEvent(const PointerEvent& event) -> bool;
  virtual void OnPointerCancel();
  virtual auto OnKeyEvent(const KeyEvent& event) -> bool;

  void RequestFocus();
  void ReleaseFocus();
  static void ClearFocus();
  static auto Focused() -> std::shared_ptr<Widget>;
  static auto IsFocused(const Widget* widget) noexcept -> bool;
  static void SetClickTarget(Widget* widget) noexcept;
  static auto ClickTarget() noexcept -> Widget*;

  auto Bounds() const noexcept -> const Rect&;
};
```

Rules:

- `AddChild` rejects null, self, adding an ancestor, and insertion under a
  measured leaf (for example `Text`). Adding an existing child of the same
  parent is a no-op; adding a child with another parent reparents it. Children
  are laid out in insertion order; reorder with `RemoveChild` + `AddChild`.
- `SetWidth`, `SetHeight`, `SetMin*`, `SetMax*`, `SetPadding`, `SetMargin`,
  `SetFlexGrow`, `SetFlexShrink`, `SetFlexBasis`, `SetFlexDirection`,
  `SetFlexWrap`, `SetJustifyContent`, `SetAlignItems`, `SetAlignSelf`, and
  `SetVisible` map to Taitank style. Re-setting an equal value is a no-op.
- `SetBackground` and `SetOpacity` are paint-only; `SetOpacity` clamps to
  `[0, 1]`. `SetFocusable`, `SetOnClick`, and focus requests are not layout
  changes. See [Dirty semantics](#dirty-semantics).
- `RequestFocus` is refused for non-focusable widgets and sets the owning
  tree's focus. `ReleaseFocus` clears focus only if this widget is focused.
- `AdoptTree` associates a subtree with a tree (or detaches it with `nullptr`);
  `Mount` calls it on the root. `Parent()` is valid after `Mount` even for
  trees assembled inside constructors.
- The static focus/click helpers (`ClearFocus`, `Focused`, `IsFocused`,
  `SetClickTarget`, `ClickTarget`) are compatibility entry points. They search
  mounted trees and fall back to a process-wide detached slot. New code should
  use `WidgetTree`'s methods; mounted widgets are resolved through their owning
  tree.

## Concrete widgets

- `lume.widget`: `Widget` base, `Options`, `WidgetTree`, the state layer, and
  `WidgetRegistry`.
- `lume.widget.row`: `Row`; `Build(Options)`; constructor sets `kRow`.
- `lume.widget.column`: `Column`; `Build(Options)`; constructor sets `kColumn`.
- `lume.widget.text`: `Text`; `SetText`, `SetColor`, `SetFontPath`,
  `SetFontSize`, `Value`, `Build`.
- `lume.widget.button`: `Button`; `SetLabel`, `SetTextColor`, `SetCornerRadius`,
  `SetFontSize`, `SetOnHover`, `IsHovered`, `Build`.
- `lume.widget.text_field`: `TextField`; `SetText`, `SetPlaceholder`,
  `SetFontSize`, `SetOnChanged`, `SetOnSubmit`, selection/preedit/scroll APIs,
  `Text`, `Build`.
- `lume.widget.spacer`: `Spacer`; `Build(Options)`; constructor sets
  `flex-grow: 1`.
- `lume.gesture`: `GestureDetector`; `SetChild`, `SetDragThreshold`, `SetOnTap`,
  `SetOnDragStart`, `SetOnDragUpdate`, `SetOnDragEnd`.

`lume.widget.defaults` re-exports all concrete widgets and provides
`RegisterDefaultWidgets()`. Default registration uses `RegisterIfAbsent`, so a
factory registered by the application before startup wins.

Constructor signatures:

```cpp
Text(std::string text, float font_size = 18.0F,
     Color color = Color::FromRgba8(235, 238, 245), std::string font_path = {});
Button(std::string label = "Button", std::function<void()> on_click = nullptr);
TextField(std::string placeholder = "", float font_size = 16.0F);
```

Widget-specific setters:

- `Text`: `SetText`, `SetColor`, `SetFontPath`, `SetFontSize`.
  `SetText`, `SetFontPath`, and `SetFontSize` invalidate layout; `SetColor`
  invalidates paint only. `Text` is a measured leaf: `AddChild` is rejected.
- `Button`: `SetLabel` (layout), `SetTextColor` (paint), `SetCornerRadius`
  (paint; negative values clamp to 0), `SetFontSize` (paint). A `Button` with an
  `on_click` callback captures pointer down/up, tracks a pressed visual state,
  and fires its callback. A callback-less `Button` is disabled: hit testing
  skips it so a clickable ancestor or earlier sibling receives the gesture; it
  never captures the pointer or consumes down/up. Setting a callback re-enables
  it and clearing it disables it again. An enabled Button paints a hover lift
  and reports `IsHovered()`; `SetOnHover(callback)` receives enter/leave without
  affecting hit testing. `Button` clips its paint and children to
  its bounds by default (`SetClipToBounds(false)` opts out).
- `TextField`: `SetText`, `SetPlaceholder`, `SetFontSize`, `SetOnChanged`,
  `SetOnSubmit`. `SetPlaceholder` invalidates layout; `SetFontSize` invalidates
  paint and resets the cached caret width. `SetText` always invokes
  `on_changed`, even when the text is unchanged; layout is dirtied only when
  the text changed, and paint only when the caret moved.

  `TextField::on_changed` and `on_submit` receive a `std::string_view` into an
  owned snapshot of the field's text taken immediately before the callback
  runs. The view is valid only for the duration of that invocation. A callback
  may call `SetText` (which replaces the field's stored string) and still read
  its argument afterwards: the argument remains the pre-edit snapshot. A
  callback that keeps the text beyond its return must copy it into its own
  storage.
- `GestureDetector`: `SetChild` replaces the single child; the callbacks and
  threshold do not mark the tree dirty.

## Fluent options and `Build()` factories

`Widget::Options` is a reusable value configuration. Every `With...` method is
`const` and returns a modified copy; it never mutates the receiver. That makes
a shared base style safe to reuse for several widgets.

```cpp
using Options = lume::Widget::Options;

Options base = Options().WithPadding(12.0F).WithBackground(
    lume::Color::FromRgba8(28, 31, 40));

auto title = lume::Text::Build(base.WithText("Settings").WithFontSize(22.0F));
auto action = lume::Button::Build(base.WithLabel("Save").WithOnClick([] { /* ... */ }));
auto root = lume::Column::Build(
    Options().WithPadding(16.0F).WithChildren(lume::Children(title, action)));
```

`base` is unchanged after both calls and can be reused again. `WithChildren`
sets the child list; `Children(...)` is a small helper that packs widgets into
`std::vector<std::shared_ptr<Widget>>`. `Options::Build()` builds a plain
`Widget` with base options and children; `Row::Build`, `Column::Build`,
`Spacer::Build`, `Text::Build`, `Button::Build`, and `TextField::Build` return
the concrete type.

Options merge in a fixed order: the constructor runs first (so widget defaults
such as a Button's height of 44 or a TextField's padding are applied), then
`Apply(options)` sets base fields, then the factory applies widget-specific
fields and attaches children. Unset options leave constructor defaults intact.

### Base options

These fields are applied by `Widget::Apply` and therefore by every typed
factory and by `Options::Build()`:

| Option field | `With...` | Effect |
| --- | --- | --- |
| `width`, `height` | `WithWidth`, `WithHeight` | explicit dimensions |
| `min_width`, `max_width` | `WithMinWidth`, `WithMaxWidth` | width bounds |
| `min_height`, `max_height` | `WithMinHeight`, `WithMaxHeight` | height bounds |
| `flex_grow`, `flex_shrink` | `WithFlexGrow`, `WithFlexShrink` | flex sizing |
| `flex_basis` | `WithFlexBasis` | flex basis |
| `padding`, `margin` | `WithPadding`, `WithMargin` | uniform spacing |
| `flex_direction`, `flex_wrap` | `WithFlexDirection`, `WithFlexWrap` | container axes |
| `justify_content` | `WithJustifyContent` | main-axis alignment |
| `align_items` | `WithAlignItems` | cross-axis alignment |
| `align_self` | `WithAlignSelf` | per-widget alignment |
| `visible` | `WithVisible` | layout and paint visibility |
| `focusable` | `WithFocusable` | keyboard focus eligibility |
| `background` | `WithBackground` | fill color |
| `opacity` | `WithOpacity` | paint alpha, clamped to `[0, 1]` |
| `on_click` | `WithOnClick` | click callback |
| `children` | `WithChildren` | attached by `Build()` |

### Widget-specific options

A factory ignores widget-specific fields its widget does not have. Base fields
always apply.

| Option field | `Text` | `Button` | `TextField` | `Row`/`Column`/`Spacer` | `Options::Build()` |
| --- | --- | --- | --- | --- | --- |
| `text` | initial text | ignored | initial text | ignored | ignored |
| `label` | ignored | label | ignored | ignored | ignored |
| `placeholder` | ignored | ignored | placeholder | ignored | ignored |
| `font_path` | font path | ignored | ignored | ignored | ignored |
| `font_size` | measure and paint | paint | paint and caret | ignored | ignored |
| `text_color` | text color | text color | ignored | ignored | ignored |
| `corner_radius` | ignored | corner radius | ignored | ignored | ignored |
| `on_changed`, `on_submit` | ignored | ignored | callbacks | ignored | ignored |
| `clip_to_bounds` | clip own paint (opt-in) | clip own paint and children (default on) | clip own paint (opt-in) | clip own paint (opt-in) | applies to the built widget |
| `children` | rejected (leaf) | attached | attached | attached | attached |

`Text` is a measured layout leaf, so attaching a child through `WithChildren`
is rejected (the same rule as `AddChild`). `TextField::Build` sets the
constructor placeholder and font size, then applies base options, initial text,
callbacks, and children.

`WithChildren` takes a vector, and `Children(...)` only accepts arguments
convertible to `std::shared_ptr<Widget>`. Options hold `shared_ptr`s, so an
`Options` value can be reused but its configured children are the same nodes.

## WidgetTree, focus, and pointer routing

`WidgetTree` is the production input and lifecycle path. `Application` owns one
and mounts the root passed to `Run(root)`. Tests and embedding code can also
create a `WidgetTree`, mount a root, lay it out, and dispatch events directly.

```cpp
lume::WidgetTree tree;
tree.Mount(root);
root->Layout(640.0F, 360.0F);

lume::PointerEvent down;
down.action = lume::PointerAction::kDown;
down.button = lume::PointerButton::kLeft;
down.x = 20.0F;
down.y = 20.0F;
(void)tree.DispatchPointer(down);
```

Main methods:

- `Mount(root)` / `Unmount()`: adopt or detach the root subtree, repair
  constructor-built `Parent()` links, and clear focus, click target, capture,
  and pending builds. `Unmount` keeps internal parent links inside the detached
  subtree but leaves the widgets unmounted.
- `DispatchPointer(event)` / `DispatchKey(event)`: production routing.
- `Build()`: run one scheduled rebuild pass; `MarkNeedsBuild(widget)` schedules
  a mounted widget; `PendingBuilds()` reports queued rebuilds.
- `RequestFocus`, `ClearFocus`, `Focused`, `IsFocused`, `SetClickTarget`,
  `ClickTarget`, `PointerCapture`: per-tree routing state.

Pointer routing:

1. **Down:** any gesture still in flight for the same pointer id is cancelled. The
   root hit-tests the event position (invisible widgets and positions outside
   bounds are skipped; widgets whose `HitTestSelf()` returns false, such as a
   callback-less `Button`, are skipped too while their children remain eligible).
   If nothing is hit, the event is unhandled. Otherwise the hit widget becomes
   that pointer's captured target. The tree builds the ancestor chain from the
   hit target to the root and selects the nearest widget in that chain (starting
   at the hit target) with a click callback as the click target. The event
   bubbles from the hit target upward until a widget returns `true`.
2. **Move/up:** delivered to the pointer's captured target and bubbled through
   its pinned ancestor chain. On up, that pointer's click target and capture are
   cleared and `OnPointerCancel(const PointerEvent&)` is called on the chain
   after the up handlers run. If a callback already removed or hid the subtree,
   the gesture is aborted and the up is not delivered to stale state.
3. The full chain is pinned with `shared_ptr` before callbacks run, so a
   callback may remove the target or an ancestor and bubbling still completes
   safely.

`PointerEvent::pointer_id` identifies the pointer (`0` is the mouse; platform
adapters currently emit 0 only). `WidgetTree` keeps capture and click target per
id: `PointerCapture(id)` / `ClickTarget(id)`, while the no-argument forms are the
legacy mouse views. A pointer-aware `OnPointerCancel(const PointerEvent&)` hook
defaults to forwarding to the legacy no-argument form.

Hover: an uncaptured mouse move hit-tests the root and updates
`WidgetTree::Hovered()`. On a hit-target change, the old target receives
`OnHoverEvent(false)` and the new target `OnHoverEvent(true)` (hit target only).
Hiding/detaching/destroying/unmounting the hovered subtree clears hover. A
`Button` with `on_click` reports `IsHovered()` and paints a small hover lift
(`SetOnHover` receives the transitions); a callback-less Button never hovers and
remains hit-test transparent. A hover change reports the move as handled only
when a hover handler advanced the scene generation, so a static tree still
skips the frame.

`Widget::OnPointerEvent` sets pressed state on down and requests focus when the
widget is focusable. On up it invokes `on_click` only when the widget is the
tree's click target (the nearest click target in the chain), the press started
on it, and the pointer is still inside its bounds. A `Button` with an `on_click`
callback consumes down/up and toggles its pressed visual state; a callback-less
`Button` is transparent to hit testing. `TextField` consumes down/up and
requests focus; `GestureDetector` handles tap and drag through the same routing.

Keyboard routing: key events go only to the tree's focused widget. A widget
becomes focusable with `SetFocusable(true)` and requests focus with
`RequestFocus()`. `ReleaseFocus` clears only that widget's focus; `ClearFocus`
clears the tree's focus. Hiding, detaching, or destroying a subtree clears
focus, click target, and pointer capture that point into it. State remains
mounted when a subtree is only hidden (`SetVisible(false)`); it is disposed when
the subtree is detached or the tree is unmounted.

`WidgetTree` state is per tree. Multiple trees in one process do not share
focus, hover, or capture. Pointer capture ends when the gesture completes, when
a new down for that pointer starts, when the captured subtree is detached,
hidden, or destroyed, or when the tree is unmounted.

### TextField selection, IME preedit, and scrolling

`TextField` is single-line and uses UTF-8 byte offsets at code-point boundaries.
`GetSelection()` returns an ordered `TextSelection{start,end}`; `Cursor()` is the
moving end and `SelectionAnchor()` the fixed end. `SelectAll()`,
`ClearSelection()`, and `SetSelection(start,end)` (clamps, snaps down, normalizes)
are programmatic entry points. Shift+Left/Right extends from the anchor,
Ctrl+A selects all, typing or IME commit replaces a selection, and
Backspace/Delete remove it. A mouse press places the caret at the nearest
boundary; a captured drag moves the focus end from that anchor.

**Preedit:** `SetPreedit(text)` paints an in-progress composition inline at the
caret without changing `Text()`; `CommitPreedit()` inserts it (replacing a
selection), advances the caret, clears preedit, and fires `on_changed` once;
`ClearPreedit()` cancels without notifying. `KeyEvent` actions `kPreedit` /
`kCommit` with `KeyEvent::text` drive the same state; Win32 maps
`WM_IME_COMPOSITION` (GCS_COMPSTR/GCS_RESULTSTR) and `WM_IME_ENDCOMPOSITION`.
X11 XIM and macOS marked text are not wired yet.

**Horizontal scrolling:** selection, text, preedit, and caret paint inside
`Save` / `ClipRect(ContentBounds())` / `Restore` and shift by `-ScrollOffset()`.
The offset follows the caret and is clamped to the text width; `CaretX()`,
`CursorAtX(x)`, `ContentBounds()`, and `ScrollOffset()` are exposed. There is no
multi-line paint, Home/End, word motion, clipboard, or undo/redo yet.

### Accessibility semantics (foundations)

`lume.widget` exports `SemanticRole` (`kNone`, `kGeneric`, `kButton`, `kText`,
`kTextField`, `kGroup`), `SemanticAction` (`kTap`, `kFocus`, `kSetText`, `kHover`,
`kDrag`), `SemanticFlag` (`kFocusable`, `kFocused`, `kDisabled`, `kSelected`,
`kChecked`, `kHovered`), `SemanticNode`, and `SemanticSnapshot`. Configure with
`SetSemanticLabel/Role/Actions/Flags` or the matching `Options` fields; semantics
never affects layout, hit testing, or paint. Stock widgets provide defaults
(Text content, Button label/tap/disabled, TextField placeholder/value/actions,
GestureDetector tap/drag). `WidgetTree::Semantics()` returns a flat pre-order
snapshot of the mounted visible tree with role, label, value, hint, bounds,
actions, flags, widget identity, and child indices. The OS screen-reader bridge
(UIA/AT-SPI/NSAccessibility), action dispatch, and native tree sync are not
implemented yet.

## State layer

`StatefulWidget` owns a `State` object and rebuilds when the State calls
`SetState`. `BuildableWidget` can build one child (`BuildWidget`/`Build`) or a
list (`BuildWidgets`/`BuildChildren`). Each build is reconciled against retained
children: widgets are the retained elements, and a rebuilt child with the same
runtime type and `Key` reuses the retained widget, its State, and its children.

```cpp
class Counter;

class CounterState : public lume::State<Counter> {
 public:
  void InitState() override { count_ = 0; }

  auto Build() -> std::shared_ptr<lume::Widget> override {
    return lume::Text::Build(
        lume::Widget::Options().WithText(std::to_string(count_)));
  }

  void Increment() {
    ++count_;
    SetState();
  }

 private:
  int count_ = 0;
};

class Counter : public lume::StatefulWidget {
 public:
  auto CreateState() -> std::unique_ptr<lume::StateBase> override {
    return std::make_unique<CounterState>();
  }

  void Increment() {
    if (auto* state = static_cast<CounterState*>(StateObject()); state != nullptr) {
      state->Increment();
    }
  }
};
```

Lifecycle and rules:

- **Mount:** `CreateState()` runs at mount, after shared ownership exists.
  The widget attaches the State to itself and its tree, calls `InitState()`,
  then builds once. `StatefulWidget` and `StatelessWidget` derive from
  `BuildableWidget`, which owns its built child or children.
- **SetState:** marks the owning widget for rebuild. Multiple `SetState` calls
  before a build pass coalesce into one rebuild. `SetState` before mount or
  after unmount is a no-op, as is a State detached from its tree. A `SetState`
  during `Build` is deferred to the next pass instead of recursing.
- **Build pass:** `WidgetTree::Build()` runs scheduled rebuilds. `Application`
  runs it every loop tick before sampling the scene generation. The rebuilt
  children are reconciled by runtime type and `Key`: same type+key reuses the
  retained child/State and refreshes configuration through `UpdateFrom()`;
  keyed children can reorder; removed children unmount; new children mount.
  Duplicate sibling keys throw `std::invalid_argument` before mutation, and a
  failed build leaves the old children intact and re-queues the widget.
- **Unmount:** `Dispose()` runs, the State is destroyed, and the built child is
  removed. Reattaching the same widget creates a fresh State and runs
  `InitState()` again. `State::SetState` after unmount is a no-op.
- **Ownership:** the widget, not the State, owns the tree node. A State holds
  only a non-owning owner pointer; the widget holds `std::unique_ptr<StateBase>`.
  `StateObject()` returns null before mount.

### Keys, multi-child builds, and retained children

Use `Options::WithKey(Key("row-3"))` (or `SetKey`) to give a rebuilt child a
stable identity. Keys are a string or a 64-bit integer; integer and string
domains are distinct. For a list, return children from `BuildChildren()` (State)
or `BuildWidgets()` (widget) instead of a single `Build()`; keyed reorders and
insertions preserve State, TextField text/cursor, focus, and animations.

```cpp
auto BuildChildren() -> std::vector<std::shared_ptr<lume::Widget>> override {
  return {
      lume::TextField::Build(lume::Widget::Options().WithKey(Key("name"))),
      lume::Button::Build(lume::Widget::Options().WithKey(Key("save")).WithLabel("Save")),
  };
}
```

Unkeyed children match by position first and then by the first unmatched
same-type sibling, so sibling insertion/removal around a stateful child keeps
it; a type change at a position remounts. Retaining the same node in a State
still works and is not required for matching children.

The built child is still available through `BuiltChild()` (first child) and
`BuiltChildren()`. `Text`, `Button`, `TextField`, and `GestureDetector`
implement `UpdateFrom` so a reused shell refreshes its configuration.

Retaining the same node in a parent State still works without keys:

```cpp
class Panel;

class PanelState : public lume::State<Panel> {
 public:
  auto Build() -> std::shared_ptr<lume::Widget> override {
    if (counter_ == nullptr) {
      counter_ = std::make_shared<Counter>();
    }
    return counter_;
  }

 private:
  std::shared_ptr<Counter> counter_;
};
```

Returning the same node is accepted by `SetBuiltChild`; it does not remount the
child and its State survives. Retaining a child only preserves state while both
the parent State and the child node stay alive; unmounting the parent still
disposes the whole subtree.

`StatelessWidget` has no State object; `Build()` runs on mount and after
`MarkNeedsBuild`/`SetState` from a parent. `BuildableWidget` exposes
`BuiltChild()` and `MarkNeedsBuild()`. `StatefulWidget::StateObject()` is a
protected accessor for subclasses that expose imperative commands.

## Text and fonts

`Text` asks `FontMetrics` (FreeType, `lume.text`) for glyph advances, kerning,
line height, and ascent. v0.1 text is single-line: `Measure` reports natural
metrics and paint draws one line; wrapping and multi-line paint are planned.

A `Text` can select a font at construction or later:

```cpp
auto title = std::make_shared<lume::Text>("Hello", 24.0F, color,
                                          "assets/Inter.ttf");
title->SetFontPath("assets/Other.ttf");

auto caption = lume::Text::Build(lume::Widget::Options()
                                     .WithText("Caption")
                                     .WithFontSize(14.0F)
                                     .WithFontPath("assets/Inter.ttf"));
```

Font selection rules:

- An empty path selects the window's default face. `Button` and `TextField` use
  the default face; only `Text` exposes `SetFontPath`/`WithFontPath`.
- `FontMetrics` caches faces per path and metrics per `(face, pixel size,
  text)`. An explicit path is loaded and cached on demand and never changes the
  default face. A path that fails to load is remembered and falls back to the
  default face, or to deterministic fallback metrics when no default exists.
- The metrics cache is bounded (4096 entries, 128 KiB of key bytes, 4096 text
  bytes per entry); overflow evicts older entries incrementally (two-generation
  probation/protected with a small ghost history), so hot entries survive a
  rotating extra label. The embedder caches one typeface per
  path (including failures) and shaped text blobs keyed by resolved typeface
  key, pixel size, and text (256 entries, 128 KiB of key bytes, 4096 text bytes
  per run) with the same bounded incremental eviction. Long runs are shaped but
  not retained.
- Font sizes are physical pixels. A valid size is finite and within
  `[1, 4096]`; invalid sizes use deterministic fallback metrics in layout and
  are skipped by the embedder when drawing; they are not cached.
- `SetFontSize` is available on all three text-bearing widgets, with different
  layout effects: on `Text` it changes measurement and layout; on `Button` and
  `TextField` the painted label/caret changes but the layout height is fixed, so
  it invalidates paint only (`TextField` also resets its caret width cache).
  Setting the same size is a no-op on all three.
- `Application::Run` loads `Config::font_path` once before mounting the root.
  If no face loads, it logs a warning and layout continues with fallback
  metrics.

## Dirty semantics

Every paint-affecting mutation advances `GlobalSceneGeneration()`. The
application compares the generation with the last painted frame (after the build
pass) and skips painting when nothing changed; see
[architecture.md](architecture.md) section 7.

Setters are idempotent: writing a value equal to the cached value is a no-op
and does not dirty layout, paint, or the scene generation. "Equal" for style
floats treats two NaNs as equal (auto dimensions and flex basis), so re-setting
`auto` is also a no-op. `SetOpacity` compares after clamping to `[0, 1]`;
`SetCornerRadius` compares after clamping to non-negative. One exception is
`SetAlignSelf`: Taitank's default is `FLEX_ALIGN_AUTO`, which Lume does not
expose, so the first explicit call always applies; later calls compare normally.

| Mutation | Equal value | Changed value |
| --- | --- | --- |
| Base style setters | no-op | Taitank style update + layout dirty |
| `SetBackground` | no-op | paint dirty |
| `SetOpacity` | no-op | paint dirty (clamped) |
| `SetVisible` | no-op | layout dirty; hiding clears subtree routing state |
| `SetFocusable` | no-op | no dirty; disabling releases focus (paint if focused) |
| `SetOnClick` | replaces callback | no dirty |
| `RequestFocus`, `ReleaseFocus`, `ClearFocus` | no-op | paint dirty when focus changes |
| `AddChild` / `RemoveChild` | duplicate/no-op | layout dirty; removal clears routing, unmounts |
| `Text::SetText` / `SetFontPath` / `SetFontSize` | no-op | layout dirty |
| `Text::SetColor` | no-op | paint dirty |
| `Button::SetLabel` | no-op | layout dirty |
| `Button::SetTextColor` / `SetCornerRadius` / `SetFontSize` | no-op | paint dirty |
| `SetClipToBounds` | no-op | paint dirty |
| `TextField::SetPlaceholder` | no-op | layout dirty |
| `TextField::SetFontSize` | no-op | paint dirty + caret cache reset |
| `TextField::SetText` | calls `on_changed` | layout dirty if changed; paint if caret moved |
| `TextField::SetOnChanged` / `SetOnSubmit` | replaces callback | no dirty |

`TextField::SetText` is the deliberate exception to "equal value is a no-op": it
always notifies `on_changed`, preserving programmatic-change callback semantics.
It still avoids unnecessary dirty marks when neither text nor caret changed.

Layout and paint:

- A layout-affecting change sets the widget's layout dirty flag, marks its
  Taitank node dirty, advances the scene generation, and propagates through
  `ParentRaw()` to the root. `Widget::Layout` takes an O(1) fast path when the
  tree is clean and the viewport is unchanged. After a dirty change, the root
  runs Taitank; clean subtrees stay cached, but the bounds refresh walks the
  widget tree. See the leaf-dirty budget in [architecture.md](architecture.md).
- `PaintTree` skips invisible widgets and widgets outside the viewport, then
  paints the widget and recurses into children. A widget with
  `SetClipToBounds(true)` brackets its paint and descendants with `Save` /
  `ClipRect(Bounds())` / `Restore`; nested clips intersect and subtrees wholly
  outside an inherited clip are skipped. Clipping is paint-only (no layout or
  hit-test effect), opt-in, and off by default; `Button` enables it by default.
  A fully transparent background
  emits no command; opacity below 1 scales the recorded color alpha. A pressed
  `Button` and a focused `TextField` bump the scene generation so their visual
  states repaint.
- Hiding a subtree (`SetVisible(false)`) cancels focus, click target, and
  pointer capture inside it but does not unmount its State. Removing the subtree
  or unmounting the tree does unmount it and dispose State.
- `Application`'s `FrameGovernor` paints on the first frame, on requested
  frames (input, resize, explicit request), when an animation advanced, when a
  coroutine resumed, or when the scene generation changed. The build pass runs
  before the generation is sampled, so a `SetState` from the current tick is
  visible immediately.

## Layout

`Application` sets the root widget to the viewport size and asks it to lay out
before painting. In tests, call `root->Layout(width, height)` after mounting and
before dispatching events. `Widget::Layout` runs Taitank from the root and
refreshes absolute `Bounds()` rects for the whole tree. `LayoutNode` validates
insertions: out-of-range indexes, measured parents, duplicates, and ancestor
cycles are rejected, and `LayoutNode::InsertChild` returns `bool` so callers can
detect failure.

A row of equal-width cells can use `SetFlexBasis(0.0F)` on every child so
Taitank distributes widths independently of the text content.

## Coordinates and high-DPI displays

Widget geometry, pointer coordinates as dispatched to widgets, and font sizes are
expressed in **logical DIPs** (96 DPI units). `SetWidth`, `SetHeight`,
`SetMinWidth`, `SetMaxWidth`, `SetMinHeight`, `SetMaxHeight`, `SetPadding`,
`SetMargin`, `SetFlexBasis`, `font_size`, `Bounds()`, and hit testing all use the
same logical space; application code does not apply its own scale factor.

The embedder owns the physical conversion. On Windows the process is per-monitor
DPI aware v2: `Config::window_width/height` are logical sizes, Windows computes
the scale from `GetDpiForWindow()/96`, sizes the physical client area
accordingly (1280x720 logical at 150% is 1920x1080 physical), converts raw
pointer coordinates back to logical DIPs, and handles `WM_DPICHANGED` (scale
update, suggested rectangle, relayout, and repaint). `BeginFrame` applies the
canvas scale so widget paint records and font sizes remain logical. X11 and the
current macOS adapter report effective scale 1.0 (macOS Retina logical-point
scaling is a follow-up). `Application::DpiScale()` exposes the current physical
per-logical factor for telemetry or asset selection only.

`tests/test_coordinate_units.cpp` covers the logical layout/hit-test space at
scale 1.0, and `tests/test_dpi_scaling.cpp` covers 1.0/1.5/2.0 scaling through
the fake-platform seam.

## Painting

Widgets paint into a `PaintContext`; the result is a `Frame` of flat render
commands. The render thread replays those commands through the embedder. Text
and font paths are copied into the frame's text arena while painting, so the
frame owns the bytes for replay and the steady-state frame path does not copy
strings per command. The command budget and text arena are bounded; commands or
text past the limit are dropped and counted. See
[architecture.md](architecture.md) section 10 for the current command set.

## Subclassing and the registry

```cpp
class Badge : public lume::Widget {
 public:
  explicit Badge(std::string text) {
    SetPadding(8.0F);
    SetBackground(lume::Color::FromRgba8(45, 52, 70));
    label_ = std::make_shared<lume::Text>(std::move(text), 14.0F);
    AddChild(label_);
  }

 private:
  std::shared_ptr<lume::Text> label_;
};
```

A widget subclass adds children in its constructor and overrides `Paint`,
`OnPointerEvent`, `OnKeyEvent`, or the lifecycle hooks as needed. Callbacks that
can remove the widget must be safe under the pinning rules described above;
`weak_from_this().lock()` is the pattern the built-in widgets use.

Register a type when it must be created by name:

```cpp
lume::WidgetRegistry::Instance().Register(
    "Badge", [] { return std::make_shared<Badge>("new"); });
auto badge = lume::WidgetRegistry::Instance().Create("Badge");
```

`Create` uses heterogeneous lookup on the registry, so looking up a
`std::string_view` does not allocate a temporary key. `Register` overwrites an
existing factory; `RegisterIfAbsent` keeps the existing one.
`RegisterDefaultWidgets()` registers `Widget`, `Row`, `Column`, `Text`,
`Button`, `TextField`, and `Spacer` with `RegisterIfAbsent`.
