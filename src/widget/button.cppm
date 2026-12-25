// Button widget. Layout is Taitank; drawing is a render-command sequence.
export module lume.widget.button;

import std;
import lume.core;
import lume.render;
import lume.widget;

export namespace lume {

class Button : public Widget {
 public:
  explicit Button(std::string label = "Button", std::function<void()> on_click = nullptr);
  auto SetLabel(std::string label) -> Button&;
  auto SetTextColor(const Color& color) -> Button&;
  auto SetCornerRadius(float radius) -> Button&;
  // The label is painted, not measured by the layout node, so a font size
  // change invalidates paint only.
  auto SetFontSize(float font_size) -> Button&;
  // Hover callback: invoked with true when the mouse enters the Button and
  // false when it leaves. Supplying a callback does not affect hit testing; a
  // callback-less Button stays disabled and never receives hover.
  auto SetOnHover(std::function<void(bool)> callback) -> Button&;

  // True while the mouse is over an enabled Button (between enter and leave).
  [[nodiscard]] auto IsHovered() const noexcept -> bool {
    return visual_hovered_ && HasOnClick();
  }

  auto OnPointerEvent(const PointerEvent& event) -> bool override;
  void OnPointerCancel() override;
  void OnPointerCancel(const PointerEvent& event) override;
  void OnHoverEvent(bool entered) override;

  // RTTI-free reconciliation identity for Button; see Widget::TypeId().
  [[nodiscard]] auto TypeId() const noexcept -> const void* override;

  [[nodiscard]] static auto Build(Widget::Options options = {}) -> std::shared_ptr<Button>;

 protected:
  // Copies label, colors, font size, and base configuration onto a retained
  // Button when a parent rebuild reuses it. Callbacks are not copied here: the
  // base OnUpdate() adopts a declarative on_click from Options and an
  // imperative callback (SetOnClick/SetOnHover) stays with the retained Button.
  void UpdateFrom(const Widget& next) override;
  // A Button without an on_click callback is disabled: it does not participate
  // in hit testing, so pointer events fall through to a clickable ancestor or
  // earlier sibling. Setting a callback re-enables hit testing dynamically.
  [[nodiscard]] auto HitTestSelf() const noexcept -> bool override;
  void Paint(PaintContext& context) const override;
  void CollectSemantics(SemanticsNode& node) const override;

 private:
  std::string label_;
  Color text_color_ = Color::FromRgba8(240, 243, 248);
  float font_size_ = 16.0F;
  float corner_radius_ = 8.0F;
  bool visual_pressed_ = false;
  bool visual_hovered_ = false;
  std::uint32_t press_pointer_id_ = 0;
  std::function<void(bool)> on_hover_;
};

}  // namespace lume
