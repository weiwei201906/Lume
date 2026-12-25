module;

#include <algorithm>

module lume.widget.button;

import std;
import lume.core;
import lume.render;
import lume.text;
import lume.widget;

namespace lume {

Button::Button(std::string label, std::function<void()> on_click) : label_(std::move(label)) {
  SetHeight(44.0F);
  SetPadding(12.0F);
  SetBackground(Color::FromRgba8(48, 54, 70));
  // The label is painted at a fixed layout height and centered, so a long
  // label can be wider than the button. Clip the button's paint and any
  // children to its bounds by default; SetClipToBounds(false) opts out.
  SetClipToBounds(true);
  SetSemanticRole(SemanticRole::kButton);
  SetOnClick(std::move(on_click));
}

auto Button::SetLabel(std::string label) -> Button& {
  if (label_ == label) {
    return *this;
  }
  label_ = std::move(label);
  MarkNeedsLayout();
  return *this;
}

auto Button::SetTextColor(const Color& color) -> Button& {
  if (color == text_color_) {
    return *this;
  }
  text_color_ = color;
  MarkPaintDirty();
  return *this;
}

auto Button::SetCornerRadius(float radius) -> Button& {
  const float clamped = std::max(0.0F, radius);
  if (clamped == corner_radius_) {
    return *this;
  }
  corner_radius_ = clamped;
  MarkPaintDirty();
  return *this;
}

auto Button::SetFontSize(float font_size) -> Button& {
  if (font_size == font_size_) {
    return *this;
  }
  font_size_ = font_size;
  MarkPaintDirty();
  return *this;
}

auto Button::SetOnHover(std::function<void(bool)> callback) -> Button& {
  on_hover_ = std::move(callback);
  return *this;
}

void Button::UpdateFrom(const Widget& next) {
  const auto& source = static_cast<const Button&>(next);
  Widget::UpdateFrom(source);
  SetLabel(source.label_);
  SetTextColor(source.text_color_);
  SetCornerRadius(source.corner_radius_);
  SetFontSize(source.font_size_);
  // on_hover_ is intentionally not copied: SetOnHover installs a callback on
  // this retained instance (there is no Options::WithOnHover), and a fresh
  // shell's default-empty callback must not clear it.
}

auto Button::TypeId() const noexcept -> const void* {
  return TypeTag<Button>();
}

auto Button::OnPointerEvent(const PointerEvent& event) -> bool {
  const Point point{event.x, event.y};
  const bool inside = Bounds().Contains(point);
  if (event.action == PointerAction::kDown) {
    // Only the pointer that owns the press may move the pressed visual; a
    // second pointer on the same Button is ignored until the first releases.
    if (inside && (!visual_pressed_ || event.pointer_id == press_pointer_id_)) {
      press_pointer_id_ = event.pointer_id;
      if (!visual_pressed_) {
        visual_pressed_ = true;
        MarkPaintDirty();
      }
      const bool handled = Widget::OnPointerEvent(event);
      // A callback-less Button is disabled. It keeps the legacy pressed visual
      // for direct OnPointerEvent calls, but never consumes down/up: bubbling
      // can reach a clickable ancestor, and in a mounted tree HitTestSelf()
      // skips it entirely so it never captures the pointer.
      return HasOnClick() || handled;
    }
    return Widget::OnPointerEvent(event);
  }
  if (event.action == PointerAction::kUp) {
    if (visual_pressed_ && event.pointer_id == press_pointer_id_) {
      visual_pressed_ = false;
      MarkPaintDirty();
    }
    const bool handled = Widget::OnPointerEvent(event);
    return HasOnClick() || handled;
  }
  return Widget::OnPointerEvent(event);
}

auto Button::HitTestSelf() const noexcept -> bool {
  return HasOnClick();
}

auto Button::Build(Widget::Options options) -> std::shared_ptr<Button> {
  auto widget = std::make_shared<Button>(options.label.value_or("Button"));
  widget->Apply(options);
  if (options.text_color.has_value()) {
    widget->SetTextColor(*options.text_color);
  }
  if (options.corner_radius.has_value()) {
    widget->SetCornerRadius(*options.corner_radius);
  }
  if (options.font_size.has_value()) {
    widget->SetFontSize(*options.font_size);
  }
  for (const auto& child : options.children) {
    widget->AddChild(child);
  }
  return widget;
}

void Button::OnPointerCancel() {
  if (visual_pressed_) {
    visual_pressed_ = false;
    MarkPaintDirty();
  }
  press_pointer_id_ = 0;
  Widget::OnPointerCancel();
}

void Button::OnPointerCancel(const PointerEvent& event) {
  // A release/cancel for another pointer must not clear this Button's press
  // visual or its base press state.
  if (visual_pressed_ && event.pointer_id != press_pointer_id_) {
    return;
  }
  OnPointerCancel();
}

void Button::OnHoverEvent(bool entered) {
  // Disabled (callback-less) Buttons never receive hover through hit testing
  // and do not show a hover state even for direct calls. A Button that becomes
  // disabled while hovered still delivers the matching leave.
  if (!HasOnClick()) {
    if (!entered && visual_hovered_) {
      visual_hovered_ = false;
      MarkPaintDirty();
      auto callback = on_hover_;
      if (callback) {
        callback(false);
      }
    }
    return;
  }
  if (visual_hovered_ == entered) {
    return;
  }
  visual_hovered_ = entered;
  MarkPaintDirty();
  // Snapshot the callback before invoking: it may replace itself or remove the
  // Button, so no member is touched afterwards.
  auto callback = on_hover_;
  if (callback) {
    callback(entered);
  }
}

void Button::CollectSemantics(SemanticsNode& node) const {
  Widget::CollectSemantics(node);
  if (node.label.empty()) {
    node.label = label_;
  }
  if (!HasOnClick()) {
    node.flags |= SemanticFlag::kDisabled;
  }
}

void Button::Paint(PaintContext& context) const {
  Color background = Background();
  if (visual_pressed_) {
    background.red = std::min(1.0F, background.red + 0.12F);
    background.green = std::min(1.0F, background.green + 0.12F);
    background.blue = std::min(1.0F, background.blue + 0.12F);
  } else if (visual_hovered_ && HasOnClick()) {
    // Hover is a subtler lift than the pressed state.
    background.red = std::min(1.0F, background.red + 0.06F);
    background.green = std::min(1.0F, background.green + 0.06F);
    background.blue = std::min(1.0F, background.blue + 0.06F);
  }
  background.alpha *= Opacity();
  if (background.alpha > 0.0F) {
    context.DrawRRect(Bounds(), background, corner_radius_);
  }

  const TextMetrics metrics = FontMetrics::Instance().Measure(label_, font_size_);
  const float x = Bounds().left + (Bounds().Width() - metrics.width) * 0.5F;
  const float y = Bounds().top + CenteredTextBaseline(metrics, Bounds().Height());
  Color text_color = text_color_;
  text_color.alpha *= Opacity();
  context.DrawText(label_, {x, y}, font_size_, text_color);
}

}  // namespace lume
