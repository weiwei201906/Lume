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
                Color color = Color::FromRgba8(235, 238, 245), std::string font_path = {});
  auto SetText(std::string text) -> Text&;
  auto SetColor(const Color& color) -> Text&;
  auto SetFontPath(std::string font_path) -> Text&;
  // Font size feeds the text measure function, so it invalidates layout.
  auto SetFontSize(float font_size) -> Text&;

  [[nodiscard]] static auto Build(Widget::Options options = {}) -> std::shared_ptr<Text>;

  [[nodiscard]] auto Value() const noexcept -> const std::string& {
    return text_;
  }

 protected:
  void UpdateFrom(const Widget& next) override;
  void Paint(PaintContext& context) const override;
  void CollectSemantics(SemanticsNode& node) const override;
  auto Measure(float max_width, float max_height) const -> Size;

 private:
  std::string text_;
  std::string font_path_;
  float font_size_;
  Color color_;
};

}  // namespace lume
