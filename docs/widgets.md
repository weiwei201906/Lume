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

A `Text` can select a font at construction or later:

```cpp
auto title = std::make_shared<lume::Text>("Hello", 24.0F, color,
                                          "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf");
title->SetFontPath("assets/Inter.ttf");
```

The embedder caches both the typeface and the shaped `TextBlob` by font path,
so switching fonts does not re-shape every frame. An empty path uses the
window's default font.

`TextField` is a focusable widget. Pointer down requests focus, and the
application routes `KeyEvent` values to `Widget::Focused()`. Supported editing
keys are backspace, delete, left, right, enter, and escape.

## Layout

`Application` sets the root widget to the viewport size and asks it to lay out
before painting. `Widget::Layout` skips a Taitank pass when no style changed and
the viewport size is unchanged; a dirty child propagates through weak parent
links to the root.

A row of equal-width cells can use `SetFlexBasis(0.0F)` on every child so
Taitank distributes widths independently of the text content.

## Coordinates and high-DPI displays

Widget geometry is expressed in **physical device pixels**. `SetWidth`,
`SetHeight`, `SetMinWidth`, `SetMaxWidth`, `SetMinHeight`, `SetMaxHeight`,
`SetPadding`, `SetMargin`, `SetFlexBasis`, and `font_size` values are device
pixels; `Bounds()` and pointer event coordinates use the same space. There is
no logical (DIP) unit in v0.1 and no implicit scale factor anywhere in the
widget, layout, or paint path.

The platform adapters agree on device pixels. On Windows the process is
per-monitor DPI aware, so the OS sends raw client-area coordinates and does not
bitmap-stretch the window. On macOS the embedder multiplies Cocoa points by the
backing scale factor. X11 event coordinates are already device pixels. In all
three cases a 1280x720 (device-pixel) window lays out at exactly 1280x720 widget
pixels, which is what `tests/test_coordinate_units.cpp` checks.

Known gap: Lume has no DPI scaling policy. It does not handle `WM_DPICHANGED`,
does not relayout when the window moves to a display with a different scale
factor, and does not expose a scale factor to applications. On a 150% display
the UI is therefore physically smaller than a DIP-based UI. An application that
needs scaling must multiply its own dimensions and font sizes for now; a future
embedder-level logical-DIP layer can add scaling without changing the widget
API.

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


