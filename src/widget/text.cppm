// Text widget. Measurement goes through FreeType; layout goes through Taitank.
export module lume.widget.text;

import std;
import lume.core;
import lume.render;
import lume.text;
import lume.widget;

export namespace lume {

class Text : public Widget {
 public:
  explicit Text(std::string text, float font_size = 18.0F,
                Color color = Color::FromRgba8(235, 238, 245));
  auto SetText(std::string text) -> Text&;
  auto SetColor(const Color& color) -> Text&;

  [[nodiscard]] auto Value() const noexcept -> const std::string& {
    return text_;
  }

 protected:
  void Paint(PaintContext& context) const override;
  auto Measure(float max_width, float max_height) const -> Size;

 private:
  std::string text_;
  float font_size_;
  Color color_;
};

}  // namespace lume
