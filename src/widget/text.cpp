module;

module lume.widget.text;

import std;
import lume.core;
import lume.render;
import lume.text;
import lume.widget;

namespace lume {

Text::Text(std::string text, float font_size, Color color, std::string font_path)
    : text_(std::move(text)),
      font_path_(std::move(font_path)),
      font_size_(font_size),
      color_(color) {
  LayoutNodeRef()->SetTextNode();
  SetSemanticRole(SemanticRole::kText);
  // The callback is owned by this widget's LayoutNode and is only invoked
  // while the widget is alive through a shared_ptr.
  LayoutNodeRef()->SetMeasureFunction(
      [this](float max_width, float max_height) { return Measure(max_width, max_height); });
}

auto Text::SetText(std::string text) -> Text& {
  if (text_ == text) {
    return *this;
  }
  // MarkNeedsLayout also bumps the scene generation, so the new string is
  // painted on the next frame.
  text_ = std::move(text);
  InvalidateMetrics();
  MarkNeedsLayout();
  return *this;
}

auto Text::SetColor(const Color& color) -> Text& {
  if (color == color_) {
    return *this;
  }
  color_ = color;
  MarkPaintDirty();
  return *this;
}

auto Text::SetFontPath(std::string font_path) -> Text& {
  if (font_path_ == font_path) {
    return *this;
  }
  font_path_ = std::move(font_path);
  InvalidateMetrics();
  MarkNeedsLayout();
  return *this;
}

auto Text::SetFontSize(float font_size) -> Text& {
  if (font_size == font_size_) {
    return *this;
  }
  font_size_ = font_size;
  InvalidateMetrics();
  MarkNeedsLayout();
  return *this;
}

auto Text::TypeId() const noexcept -> const void* {
  return TypeTag<Text>();
}

void Text::UpdateFrom(const Widget& next) {
  const auto& source = static_cast<const Text&>(next);
  Widget::UpdateFrom(source);
  SetText(source.text_);
  SetColor(source.color_);
  SetFontPath(source.font_path_);
  SetFontSize(source.font_size_);
}

void Text::Paint(PaintContext& context) const {
  Widget::Paint(context);
  const Rect& bounds = Bounds();
  const TextMetrics& metrics = CachedMetrics();
  Color color = color_;
  color.alpha *= Opacity();
  context.DrawText(text_, {bounds.left, bounds.top + TopTextBaseline(metrics)}, font_size_, color,
                   font_path_);
}

void Text::CollectSemantics(SemanticsNode& node) const {
  Widget::CollectSemantics(node);
  if (node.label.empty()) {
    node.label = text_;
  }
}

auto Text::Build(Widget::Options options) -> std::shared_ptr<Text> {
  auto widget = std::make_shared<Text>(options.text.value_or(""), options.font_size.value_or(18.0F),
                                       options.text_color.value_or(Color::FromRgba8(235, 238, 245)),
                                       options.font_path.value_or(""));
  widget->Apply(options);
  for (const auto& child : options.children) {
    widget->AddChild(child);
  }
  return widget;
}

auto Text::Measure(float /*max_width*/, float /*max_height*/) const -> Size {
  // v0.1 is single-line text: report the natural metrics. Wrapping and
  // multi-line paint will be added together with shaping.
  const TextMetrics& metrics = CachedMetrics();
  return Size{metrics.width, metrics.height};
}

auto Text::CachedMetrics() const -> const TextMetrics& {
  const std::uint64_t generation = FontMetrics::Instance().Generation();
  if (metrics_valid_ && metrics_generation_ == generation) {
    ++metrics_cache_hits_;
    return metrics_;
  }
  // Read the generation before measuring: if the default face changes after
  // this measurement, the stored generation is already stale and the next call
  // measures again.
  metrics_ = FontMetrics::Instance().Measure(text_, font_size_, font_path_);
  metrics_generation_ = generation;
  metrics_valid_ = true;
  ++metrics_cache_misses_;
  return metrics_;
}

}  // namespace lume
