module;

#include <algorithm>
#include <cmath>

module lume.widget;

import std;
import lume.core;
import lume.layout;
import lume.render;
import lume.text;

namespace lume {

Widget::Widget() : layout_(std::make_shared<LayoutNode>()) {}

Widget::~Widget() {
  // Destroy child layout nodes before this widget's node. Taitank keeps raw
  // child pointers, but it does not touch them during node destruction.
  children_.clear();
}

auto Widget::AddChild(std::shared_ptr<Widget> child) -> Widget& {
  if (child == nullptr) {
    return *this;
  }
  child->parent_raw_ = this;
  child->parent_ = weak_from_this();
  layout_->InsertChild(child->layout_, static_cast<std::uint32_t>(children_.size()));
  children_.push_back(std::move(child));
  return *this;
}

auto Widget::SetBackground(const Color& color) -> Widget& {
  background_ = color;
  return *this;
}

auto Widget::SetOpacity(float opacity) -> Widget& {
  opacity_ = std::clamp(opacity, 0.0F, 1.0F);
  return *this;
}

auto Widget::SetWidth(float width) -> Widget& {
  layout_->SetWidth(width);
  return *this;
}

auto Widget::SetHeight(float height) -> Widget& {
  layout_->SetHeight(height);
  return *this;
}

auto Widget::SetFlexGrow(float grow) -> Widget& {
  layout_->SetFlexGrow(grow);
  return *this;
}

auto Widget::SetPadding(float padding) -> Widget& {
  layout_->SetPadding(padding);
  return *this;
}

auto Widget::SetMargin(float margin) -> Widget& {
  layout_->SetMargin(margin);
  return *this;
}

auto Widget::SetFlexDirection(FlexDirection direction) -> Widget& {
  layout_->SetFlexDirection(direction);
  return *this;
}

auto Widget::SetJustifyContent(JustifyContent justify) -> Widget& {
  layout_->SetJustifyContent(justify);
  return *this;
}

auto Widget::SetAlignItems(AlignItems align) -> Widget& {
  layout_->SetAlignItems(align);
  return *this;
}

auto Widget::SetOnClick(std::function<void()> callback) -> Widget& {
  on_click_ = std::move(callback);
  return *this;
}

auto Widget::HitTest(const Point& point) -> std::shared_ptr<Widget> {
  for (auto iterator = children_.rbegin(); iterator != children_.rend(); ++iterator) {
    const auto& child = *iterator;
    if (!child->bounds_.Contains(point)) {
      continue;
    }
    auto hit = child->HitTest(point);
    if (hit != nullptr) {
      return hit;
    }
  }
  if (bounds_.Contains(point)) {
    return shared_from_this();
  }
  return nullptr;
}

auto Widget::OnPointerEvent(const PointerEvent& event) -> bool {
  const Point point{event.x, event.y};
  if (event.action == PointerAction::kDown) {
    if (bounds_.Contains(point)) {
      pressed_ = true;
    }
    return false;
  }
  if (event.action == PointerAction::kUp) {
    const bool was_pressed = pressed_;
    pressed_ = false;
    if (was_pressed && bounds_.Contains(point) && on_click_) {
      on_click_();
      return true;
    }
  }
  return false;
}

void Widget::Layout(float width, float height) {
  if (layout_ == nullptr) {
    return;
  }
  layout_->Layout(width, height);
  UpdateBounds(0.0F, 0.0F);
}

void Widget::UpdateBounds(float parent_left, float parent_top) {
  const float left = parent_left + layout_->Left();
  const float top = parent_top + layout_->Top();
  bounds_ = Rect::FromOriginSize({left, top}, {layout_->Width(), layout_->Height()});
  for (const auto& child : children_) {
    child->UpdateBounds(left, top);
  }
}

void Widget::PaintTree(PaintContext& context) const {
  Paint(context);
  for (const auto& child : children_) {
    child->PaintTree(context);
  }
}

void Widget::Paint(PaintContext& context) const {
  Color color = background_;
  color.alpha *= opacity_;
  if (color.alpha > 0.0F) {
    context.DrawRect(bounds_, color);
  }
}

Text::Text(std::string text, float font_size, Color color)
    : text_(std::move(text)), font_size_(font_size), color_(color) {
  LayoutNodeRef()->SetTextNode();
  LayoutNodeRef()->SetMeasureFunction(
      [this](float max_width, float max_height) { return Measure(max_width, max_height); });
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

Button::Button(std::string label, std::function<void()> on_click) : label_(std::move(label)) {
  SetHeight(44.0F);
  SetPadding(12.0F);
  SetBackground(Color::FromRgba8(48, 54, 70));
  SetOnClick(std::move(on_click));
}

auto Button::SetLabel(std::string label) -> Button& {
  label_ = std::move(label);
  return *this;
}

auto Button::SetTextColor(const Color& color) -> Button& {
  text_color_ = color;
  return *this;
}

auto Button::SetCornerRadius(float radius) -> Button& {
  corner_radius_ = std::max(0.0F, radius);
  return *this;
}

auto Button::OnPointerEvent(const PointerEvent& event) -> bool {
  const Point point{event.x, event.y};
  if (event.action == PointerAction::kDown && Bounds().Contains(point)) {
    visual_pressed_ = true;
  } else if (event.action == PointerAction::kUp) {
    visual_pressed_ = false;
  }
  return Widget::OnPointerEvent(event);
}

void Button::Paint(PaintContext& context) const {
  Color background = Background();
  if (visual_pressed_) {
    background.red = std::min(1.0F, background.red + 0.12F);
    background.green = std::min(1.0F, background.green + 0.12F);
    background.blue = std::min(1.0F, background.blue + 0.12F);
  }
  background.alpha *= Opacity();
  if (background.alpha > 0.0F) {
    context.DrawRRect(Bounds(), background, corner_radius_);
  }

  const float text_width = static_cast<float>(label_.size()) * font_size_ * 0.56F;
  const float x = Bounds().left + (Bounds().Width() - text_width) * 0.5F;
  const float y = Bounds().top + (Bounds().Height() + font_size_ * 0.7F) * 0.5F;
  Color text_color = text_color_;
  text_color.alpha *= Opacity();
  context.DrawText(label_, {x, y}, font_size_, text_color);
}

auto WidgetRegistry::Instance() -> WidgetRegistry& {
  static WidgetRegistry registry;
  return registry;
}

auto WidgetRegistry::Register(std::string name, Factory factory) -> WidgetRegistry& {
  factories_.insert_or_assign(std::move(name), std::move(factory));
  return *this;
}

auto WidgetRegistry::Create(std::string_view name) const -> std::shared_ptr<Widget> {
  const auto iterator = factories_.find(std::string{name});
  if (iterator == factories_.end() || !iterator->second) {
    return nullptr;
  }
  return iterator->second();
}

auto WidgetRegistry::Contains(std::string_view name) const -> bool {
  return factories_.find(std::string{name}) != factories_.end();
}

void RegisterDefaultWidgets() {
  auto& registry = WidgetRegistry::Instance();
  registry.Register("Widget", [] { return std::make_shared<Widget>(); });
  registry.Register("Row", [] { return std::make_shared<Row>(); });
  registry.Register("Column", [] { return std::make_shared<Column>(); });
  registry.Register("Text", [] { return std::make_shared<Text>("Text"); });
  registry.Register("Button", [] { return std::make_shared<Button>(); });
}

}  // namespace lume
