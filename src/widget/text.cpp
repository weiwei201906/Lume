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
  // The callback is owned by this widget's LayoutNode and is only invoked
  // while the widget is alive through a shared_ptr.
  LayoutNodeRef()->SetMeasureFunction(
      [this](float max_width, float max_height) { return Measure(max_width, max_height); });
}

auto Text::SetText(std::string text) -> Text& {
  // MarkNeedsLayout also bumps the scene generation, so the new string is
  // painted on the next frame.
  text_ = std::move(text);
  MarkNeedsLayout();
  return *this;
}

auto Text::SetColor(const Color& color) -> Text& {
  if (color != color_) {
    MarkPaintDirty();
  }
  color_ = color;
  return *this;
}

void Text::Paint(PaintContext& context) const {
  Widget::Paint(context);
  const Rect& bounds = Bounds();
  const TextMetrics metrics = FontMetrics::Instance().Measure(text_, font_size_);
  Color color = color_;
  color.alpha *= Opacity();
  context.DrawText(text_, {bounds.left, bounds.top + TopTextBaseline(metrics)}, font_size_, color);
}

auto Text::Measure(float /*max_width*/, float /*max_height*/) const -> Size {
  // v0.1 is single-line text: report the natural metrics. Wrapping and
  // multi-line paint will be added together with shaping.
  const TextMetrics metrics = FontMetrics::Instance().Measure(text_, font_size_);
  return Size{metrics.width, metrics.height};
}

}  // namespace lume
