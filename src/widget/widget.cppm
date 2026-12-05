// Widgets, the element-like tree, layout synchronization, and painting.
//
// Ownership: a parent owns its children with shared_ptr. A child points back
// with weak_ptr, so the tree has no ownership cycles. Each widget owns one
// LayoutNode; Taitank stores raw parent/child links, which are valid for as
// long as the widget tree is alive.
export module lume.widget;

import std;
import lume.core;
import lume.layout;
import lume.render;

export namespace lume {

class Widget : public std::enable_shared_from_this<Widget> {
 public:
  Widget();
  virtual ~Widget();

  Widget(const Widget&) = delete;
  Widget& operator=(const Widget&) = delete;

  auto AddChild(std::shared_ptr<Widget> child) -> Widget&;

  [[nodiscard]] auto Children() const noexcept -> const std::vector<std::shared_ptr<Widget>>& {
    return children_;
  }

  [[nodiscard]] auto Parent() const noexcept -> std::shared_ptr<Widget> {
    return parent_.lock();
  }

  auto SetBackground(const Color& color) -> Widget&;
  auto SetOpacity(float opacity) -> Widget&;
  auto SetWidth(float width) -> Widget&;
  auto SetHeight(float height) -> Widget&;
  auto SetFlexGrow(float grow) -> Widget&;
  auto SetPadding(float padding) -> Widget&;
  auto SetMargin(float margin) -> Widget&;
  auto SetFlexDirection(FlexDirection direction) -> Widget&;
  auto SetJustifyContent(JustifyContent justify) -> Widget&;
  auto SetAlignItems(AlignItems align) -> Widget&;
  auto SetOnClick(std::function<void()> callback) -> Widget&;

  void Layout(float width, float height);
  void PaintTree(PaintContext& context) const;

  [[nodiscard]] auto HitTest(const Point& point) -> std::shared_ptr<Widget>;
  virtual auto OnPointerEvent(const PointerEvent& event) -> bool;

  [[nodiscard]] auto Bounds() const noexcept -> const Rect& {
    return bounds_;
  }

 protected:
  [[nodiscard]] auto LayoutNodeRef() const noexcept -> const std::shared_ptr<LayoutNode>& {
    return layout_;
  }

  [[nodiscard]] auto Opacity() const noexcept -> float {
    return opacity_;
  }

  virtual void Paint(PaintContext& context) const;

 private:
  void UpdateBounds(float parent_left, float parent_top);

  // Destruction order: parent_, children_, layout_. Children are destroyed
  // before this widget's Taitank node.
  std::weak_ptr<Widget> parent_;
  std::vector<std::shared_ptr<Widget>> children_;
  std::shared_ptr<LayoutNode> layout_;
  Color background_ = Color::Transparent();
  float opacity_ = 1.0F;
  Rect bounds_;
  std::function<void()> on_click_;
  bool pressed_ = false;
};

class Row : public Widget {
 public:
  Row() {
    SetFlexDirection(FlexDirection::kRow);
  }
};

class Column : public Widget {
 public:
  Column() {
    SetFlexDirection(FlexDirection::kColumn);
  }
};

class Text : public Widget {
 public:
  explicit Text(std::string text, float font_size = 18.0F,
                Color color = Color::FromRgba8(235, 238, 245));
  auto SetColor(const Color& color) -> Text&;

 protected:
  void Paint(PaintContext& context) const override;
  auto Measure(float max_width, float max_height) const -> Size;

 private:
  std::string text_;
  float font_size_;
  Color color_;
};

// Application-level widget registry. A factory creates a widget by name; the
// registry is populated during startup and read by the UI thread.
class WidgetRegistry {
 public:
  using Factory = std::function<std::shared_ptr<Widget>()>;

  static auto Instance() -> WidgetRegistry&;

  auto Register(std::string name, Factory factory) -> WidgetRegistry&;
  [[nodiscard]] auto Create(std::string_view name) const -> std::shared_ptr<Widget>;
  [[nodiscard]] auto Contains(std::string_view name) const -> bool;

 private:
  WidgetRegistry() = default;
  std::unordered_map<std::string, Factory> factories_;
};

void RegisterDefaultWidgets();

}  // namespace lume
