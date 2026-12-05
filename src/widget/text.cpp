module;

#include <cmath>

module lume.widget.text;

import std;
import lume.core;
import lume.render;
import lume.text;
import lume.widget;

namespace lume {

Text::Text(std::string text, float font_size, Color color)
    : text_(std::move(text)), font_size_(font_size), color_(color) {
  LayoutNodeRef()->SetTextNode();
  LayoutNodeRef()->SetMeasureFunction(
      [this](float max_width, float max_height) { return Measure(max_width, max_height); });
}

auto Text::SetText(std::string text) -> Text& {
  text_ = std::move(text);
  MarkNeedsLayout();
  return *this;
}

auto Text::SetColor(const Color& color) -> Text& {
  color_ = color;
  return *this;
}

void Text::Paint(PaintContext& context) const {
  Widget::Paint(context);
  const Rect& bounds = Bounds();
  Color color = color_;
  color.alpha *= Opacity();
  context.DrawText(text_, {bounds.left, bounds.top + font_size_}, font_size_, color);
}

auto Text::Measure(float max_width, float max_height) const -> Size {
  const TextMetrics metrics = FontMetrics::Instance().Measure(text_, font_size_);
  if (max_width > 0.0F && metrics.width > max_width) {
    const float lines = std::ceil(metrics.width / max_width);
    return Size{max_width, lines * metrics.height};
  }
  if (max_height > 0.0F) {
    return Size{metrics.width, std::min(metrics.height, max_height)};
  }
  return Size{metrics.width, metrics.height};
}

}  // namespace lume
