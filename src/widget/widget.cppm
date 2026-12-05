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
    if (auto parent = parent_.lock()) {
      return parent;
    }
    return parent_raw_ == nullptr ? nullptr : parent_raw_->weak_from_this().lock();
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

  [[nodiscard]] auto Background() const noexcept -> const Color& {
    return background_;
  }

  virtual void Paint(PaintContext& context) const;

 private:
  void UpdateBounds(float parent_left, float parent_top);

  // Destruction order: parent_, children_, layout_. Children are destroyed
  // before this widget's Taitank node.
  std::weak_ptr<Widget> parent_;
  Widget* parent_raw_ = nullptr;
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

class Button : public Widget {
 public:
  explicit Button(std::string label = "Button", std::function<void()> on_click = nullptr);
  auto SetLabel(std::string label) -> Button&;
  auto SetTextColor(const Color& color) -> Button&;
  auto SetCornerRadius(float radius) -> Button&;
  auto OnPointerEvent(const PointerEvent& event) -> bool override;

 protected:
  void Paint(PaintContext& context) const override;

 private:
  std::string label_;
  Color text_color_ = Color::FromRgba8(240, 243, 248);
  float font_size_ = 16.0F;
  float corner_radius_ = 8.0F;
  bool visual_pressed_ = false;
};

// Application-level widget registry. A factory creates a widget by name; the
// registry is populated during startup and read by the UI thread.
class WidgetRegistry {
 public:
  using Factory = std::function<std::shared_ptr<Widget>()>;

  static auto Instance() -> WidgetRegistry&;

  auto Register(std::string name, Factory factory) -> WidgetRegistry&;

  template <typename T>
  auto Register(std::string name) -> WidgetRegistry& {
    static_assert(std::is_base_of_v<Widget, T>, "registered types must derive from Widget");
    return Register(std::move(name), [] { return std::make_shared<T>(); });
  }

  [[nodiscard]] auto Create(std::string_view name) const -> std::shared_ptr<Widget>;
  [[nodiscard]] auto Contains(std::string_view name) const -> bool;

 private:
  WidgetRegistry() = default;
  std::unordered_map<std::string, Factory> factories_;
};

void RegisterDefaultWidgets();

}  // namespace lume
