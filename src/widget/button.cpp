module;

#include <algorithm>

module lume.widget.button;

import std;
import lume.core;
import lume.render;
import lume.widget;

namespace lume {

Button::Button(std::string label, std::function<void()> on_click) : label_(std::move(label)) {
  SetHeight(44.0F);
  SetPadding(12.0F);
  SetBackground(Color::FromRgba8(48, 54, 70));
  SetOnClick(std::move(on_click));
}

auto Button::SetLabel(std::string label) -> Button& {
  label_ = std::move(label);
  MarkNeedsLayout();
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

}  // namespace lume
