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
  auto OnPointerEvent(const PointerEvent& event) -> bool override;
  void OnPointerCancel() override;

  [[nodiscard]] static auto Build(Widget::Options options = {}) -> std::shared_ptr<Button>;

 protected:
  // Copies label, colors, font size, and base options onto a retained Button
  // when a parent rebuild reuses it.
  void UpdateFrom(const Widget& next) override;
  // A Button without an on_click callback is disabled: it does not participate
  // in hit testing, so pointer events fall through to a clickable ancestor or
  // earlier sibling. Setting a callback re-enables hit testing dynamically.
  [[nodiscard]] auto HitTestSelf() const noexcept -> bool override;
  void Paint(PaintContext& context) const override;

 private:
  std::string label_;
  Color text_color_ = Color::FromRgba8(240, 243, 248);
  float font_size_ = 16.0F;
  float corner_radius_ = 8.0F;
  bool visual_pressed_ = false;
};

}  // namespace lume
