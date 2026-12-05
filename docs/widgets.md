# Widgets

A Lume widget owns one Taitank layout node and zero or more children. Children
are held with `std::shared_ptr`; the parent link is a `std::weak_ptr`, so the
tree has no ownership cycles.

## The base class

```cpp
class Widget : public std::enable_shared_from_this<Widget> {
 public:
  auto AddChild(std::shared_ptr<Widget> child) -> Widget&;
  auto SetWidth(float width) -> Widget&;
  auto SetHeight(float height) -> Widget&;
  auto SetPadding(float padding) -> Widget&;
  auto SetMargin(float margin) -> Widget&;
  auto SetFlexGrow(float grow) -> Widget&;
  auto SetFlexBasis(float basis) -> Widget&;
  auto SetFlexDirection(FlexDirection direction) -> Widget&;
  auto SetFlexWrap(FlexWrap wrap) -> Widget&;
  auto SetJustifyContent(JustifyContent justify) -> Widget&;
  auto SetAlignItems(AlignItems align) -> Widget&;
  auto SetAlignSelf(AlignItems align) -> Widget&;
  auto SetVisible(bool visible) -> Widget&;
  auto SetFocusable(bool focusable) -> Widget&;
  auto SetOnClick(std::function<void()> callback) -> Widget&;
};
```

`SetWidth`, `SetHeight`, `SetPadding`, `SetMargin`, `SetFlexGrow`,
`SetFlexBasis`, `SetFlexShrink`, `SetFlexDirection`, `SetFlexWrap`,
`SetJustifyContent`, `SetAlignItems`, `SetAlignSelf`, and `SetVisible` map
directly to Taitank style. Every mutating call marks the parent chain dirty.

## Concrete widgets

| Module | Class | Notes |
| --- | --- | --- |
| `lume.widget` | `Widget` | base class and `WidgetRegistry` |
| `lume.widget.row` | `Row` | `FlexDirection::kRow` |
| `lume.widget.column` | `Column` | `FlexDirection::kColumn` |
| `lume.widget.text` | `Text` | FreeType measurement, single-line paint |
| `lume.widget.button` | `Button` | rounded background, pressed state, click |
| `lume.widget.text_field` | `TextField` | focus, caret, editing, submit |
| `lume.widget.spacer` | `Spacer` | `flex-grow: 1` empty space |
| `lume.gesture` | `GestureDetector` | tap and drag over a child |

`lume.widget.defaults` re-exports all concrete widgets and provides
`RegisterDefaultWidgets()`.

## Subclassing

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

Register a type when it must be created by name:

```cpp
lume::WidgetRegistry::Instance().Register(
    "Badge", [] { return std::make_shared<Badge>("new"); });
auto badge = lume::WidgetRegistry::Instance().Create("Badge");
```

`Create` uses heterogeneous lookup on the registry, so looking up a
`std::string_view` does not allocate a temporary key.

## Text and fonts

`Text` asks `FontMetrics` (FreeType, `lume.text`) for glyph advances, kerning,
line height, and ascent. When the configured font cannot be loaded, a
deterministic fallback metric keeps layout stable.

`TextField` is a focusable widget. Pointer down requests focus, and the
application routes `KeyEvent` values to `Widget::Focused()`. Supported editing
keys are backspace, delete, left, right, enter, and escape.

## Layout

`Application` sets the root widget to the viewport size and asks it to lay out
before painting. `Widget::Layout` skips a Taitank pass when no style changed and
the viewport size is unchanged; a dirty child propagates through weak parent
links to the root.

The calendar example uses a 6 by 7 grid. Each row and cell sets
`SetFlexBasis(0.0F)` so Taitank distributes equal widths independently of the
day text, which keeps the columns aligned.

## Painting

Widgets paint into a `PaintContext`; the result is a `Frame` of flat render
commands. The render thread replays those commands through the embedder. Text
commands carry a `std::string_view` into widget-owned storage, so the steady
state frame path does not copy strings.

## Input and focus

Pointer down captures the hit target for the duration of the gesture. Move and
up events are delivered to the captured target and bubble through `Parent()`.
This is what lets a `GestureDetector` continue receiving a drag after the
pointer leaves its bounds.

Keyboard events are delivered only to the focused widget. A widget becomes
focusable with `SetFocusable(true)` and requests focus with `RequestFocus()`.

## Example

`examples/calendar.cpp` is a calendar application with:

- previous/next month buttons;
- a Taitank 6 by 7 month grid;
- today and selected-day highlighting;
- a year text field with submit handling;
- resize-aware layout and a dark title bar.


