// Single-line text field with keyboard editing.
export module lume.widget.text_field;

import std;
import lume.core;
import lume.render;
import lume.widget;

export namespace lume {

class TextField : public Widget {
 public:
  explicit TextField(std::string placeholder = "", float font_size = 16.0F);
  auto SetText(std::string text) -> TextField&;
  auto SetPlaceholder(std::string placeholder) -> TextField&;
  // The field is painted at a fixed layout height; a font size change
  // invalidates paint and the cached caret width only.
  auto SetFontSize(float font_size) -> TextField&;
  auto SetOnChanged(std::function<void(std::string_view)> callback) -> TextField&;
  auto SetOnSubmit(std::function<void(std::string_view)> callback) -> TextField&;
  auto OnPointerEvent(const PointerEvent& event) -> bool override;
  auto OnKeyEvent(const KeyEvent& event) -> bool override;

  [[nodiscard]] static auto Build(Widget::Options options = {}) -> std::shared_ptr<TextField>;

  [[nodiscard]] auto Text() const noexcept -> const std::string& {
    return text_;
  }

 protected:
  void Paint(PaintContext& context) const override;

 private:
  void InsertCharacter(char32_t character);
  void NotifyChanged();

  std::string text_;
  std::string placeholder_;
  float font_size_;
  std::size_t cursor_ = 0;
  mutable std::size_t cached_cursor_ = std::numeric_limits<std::size_t>::max();
  mutable float cached_caret_width_ = 0.0F;
  std::function<void(std::string_view)> on_changed_;
  std::function<void(std::string_view)> on_submit_;
};

}  // namespace lume
