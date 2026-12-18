// Widget base class and the application-level widget registry.
//
// Ownership: a parent owns its children with shared_ptr. A child points back
// with weak_ptr, so the tree has no ownership cycles. Each widget owns one
// LayoutNode; Taitank stores raw parent/child links, which are valid for as
// long as the widget tree is alive.
//
// Concrete widgets live in their own modules and are re-exported
// by lume.widget.defaults.
export module lume.widget;

import std;
import lume.core;
import lume.layout;
import lume.render;

export namespace lume {

// Monotonic paint generation for the widget tree.
//
// Every mutation that can change painted output bumps the value. The
// application compares the current value with the one it last submitted and
// skips painting when neither input, animations, coroutines, nor the generation
// changed. The type is a plain counter so it can be unit-tested on its own; the
// process-wide instance below is owned by the UI thread.
class SceneGeneration {
 public:
  void MarkDirty() noexcept {
    ++generation_;
  }

  [[nodiscard]] auto Value() const noexcept -> std::uint64_t {
    return generation_;
  }

 private:
  std::uint64_t generation_ = 0;
};

// Process-wide scene generation used by widgets and the application loop.
// UI-thread only, like the widget tree itself.
[[nodiscard]] auto GlobalSceneGeneration() -> SceneGeneration&;

// Marks the painted scene dirty. Equivalent to
// GlobalSceneGeneration().MarkDirty().
void MarkPaintDirty() noexcept;

class Widget : public std::enable_shared_from_this<Widget> {
 public:
  Widget();
  virtual ~Widget();

  Widget(const Widget&) = delete;
  Widget& operator=(const Widget&) = delete;

  auto AddChild(std::shared_ptr<Widget> child) -> Widget&;
  auto RemoveChild(const std::shared_ptr<Widget>& child) -> Widget&;

  [[nodiscard]] auto Children() const noexcept -> const std::vector<std::shared_ptr<Widget>>& {
    return children_;
  }

  [[nodiscard]] auto Parent() const noexcept -> std::shared_ptr<Widget> {
    return parent_.lock();
  }

  // Non-owning back-pointer for hot traversal paths. It is set on attach and
  // cleared on detach or parent destruction, so it stays valid for widgets
  // built inside a constructor where weak_from_this() is still empty.
  [[nodiscard]] auto ParentRaw() const noexcept -> Widget* {
    return parent_raw_;
  }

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

  [[nodiscard]] auto HasOnClick() const noexcept -> bool {
    return static_cast<bool>(on_click_);
  }

  void Layout(float width, float height);
  void PaintTree(PaintContext& context) const;

  [[nodiscard]] auto HitTest(const Point& point) -> std::shared_ptr<Widget>;
  virtual auto OnPointerEvent(const PointerEvent& event) -> bool;
  virtual void OnPointerCancel();
  virtual auto OnKeyEvent(const KeyEvent& event) -> bool;

  void RequestFocus();
  static void ClearFocus();
  [[nodiscard]] static auto Focused() -> std::shared_ptr<Widget>;
  [[nodiscard]] static auto IsFocused(const Widget* widget) noexcept -> bool;
  static void SetClickTarget(Widget* widget) noexcept;
  [[nodiscard]] static auto ClickTarget() noexcept -> Widget*;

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

  void MarkNeedsLayout();

  virtual void Paint(PaintContext& context) const;

 private:
  void UpdateBounds(float parent_left, float parent_top);
  void AdoptChildren();
  [[nodiscard]] auto HitTestRaw(const Point& point) -> Widget*;

  // Destruction order: parent_, children_, layout_. Children are destroyed
  // before this widget's Taitank node. parent_raw_ is the lock-free traversal
  // form of parent_ (the weak_ptr is only needed for the owning Parent() API)
  // and is cleared wherever parent_ is cleared.
  std::weak_ptr<Widget> parent_;
  Widget* parent_raw_ = nullptr;
  std::vector<std::shared_ptr<Widget>> children_;
  bool children_adopted_ = false;
  std::shared_ptr<LayoutNode> layout_;
  Color background_ = Color::Transparent();
  float opacity_ = 1.0F;
  Rect bounds_;
  // Last values applied to Taitank. The defaults mirror Taitank's own style
  // defaults: NaN means auto for dimensions, min/max dimensions, and flex
  // basis, while padding, margin, grow, and shrink start at zero. Comparing
  // against this cache keeps repeated setters from bumping the scene
  // generation or the layout dirty flag. align_self_ stays empty until set
  // because Taitank's default is FLEX_ALIGN_AUTO, which Lume does not expose.
  float style_width_ = std::numeric_limits<float>::quiet_NaN();
  float style_height_ = std::numeric_limits<float>::quiet_NaN();
  float style_min_width_ = std::numeric_limits<float>::quiet_NaN();
  float style_max_width_ = std::numeric_limits<float>::quiet_NaN();
  float style_min_height_ = std::numeric_limits<float>::quiet_NaN();
  float style_max_height_ = std::numeric_limits<float>::quiet_NaN();
  float style_flex_grow_ = 0.0F;
  float style_flex_shrink_ = 0.0F;
  float style_flex_basis_ = std::numeric_limits<float>::quiet_NaN();
  float style_padding_ = 0.0F;
  float style_margin_ = 0.0F;
  FlexDirection style_flex_direction_ = FlexDirection::kColumn;
  FlexWrap style_flex_wrap_ = FlexWrap::kNoWrap;
  JustifyContent style_justify_content_ = JustifyContent::kStart;
  AlignItems style_align_items_ = AlignItems::kStretch;
  std::optional<AlignItems> style_align_self_;
  float layout_width_ = -1.0F;
  float layout_height_ = -1.0F;
  bool layout_dirty_ = true;
  std::function<void()> on_click_;
  bool pressed_ = false;
  bool focusable_ = false;
  bool visible_ = true;
};

// Application-level widget registry. A factory creates a widget by name; the
// registry is populated during startup and read by the UI thread.
class WidgetRegistry {
 public:
  using Factory = std::function<std::shared_ptr<Widget>()>;

  static auto Instance() -> WidgetRegistry&;

  auto Register(std::string name, Factory factory) -> WidgetRegistry&;
  auto RegisterIfAbsent(std::string name, Factory factory) -> WidgetRegistry&;

  template <typename T>
  auto Register(std::string name) -> WidgetRegistry& {
    static_assert(std::is_base_of_v<Widget, T>, "registered types must derive from Widget");
    return Register(std::move(name), [] { return std::make_shared<T>(); });
  }

  template <typename T>
  auto RegisterIfAbsent(std::string name) -> WidgetRegistry& {
    static_assert(std::is_base_of_v<Widget, T>, "registered types must derive from Widget");
    return RegisterIfAbsent(std::move(name), [] { return std::make_shared<T>(); });
  }

  [[nodiscard]] auto Create(std::string_view name) const -> std::shared_ptr<Widget>;
  [[nodiscard]] auto Contains(std::string_view name) const -> bool;

 private:
  struct TransparentHash {
    // Required spelling for standard-library heterogeneous lookup.
    // NOLINTNEXTLINE(readability-identifier-naming)
    using is_transparent = void;

    auto operator()(std::string_view value) const noexcept -> std::size_t {
      return std::hash<std::string_view>{}(value);
    }

    auto operator()(const std::string& value) const noexcept -> std::size_t {
      return (*this)(std::string_view{value});
    }
  };

  struct TransparentEqual {
    // Required spelling for standard-library heterogeneous lookup.
    // NOLINTNEXTLINE(readability-identifier-naming)
    using is_transparent = void;

    auto operator()(std::string_view left, std::string_view right) const noexcept -> bool {
      return left == right;
    }
  };

  WidgetRegistry() = default;
  std::unordered_map<std::string, Factory, TransparentHash, TransparentEqual> factories_;
};

}  // namespace lume
