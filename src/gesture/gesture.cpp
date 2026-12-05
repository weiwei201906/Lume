module;

module lume.gesture;

import std;
import lume.core;
import lume.layout;
import lume.widget;

namespace lume {

GestureDetector::GestureDetector() {
  SetFlexDirection(FlexDirection::kColumn);
  SetAlignItems(AlignItems::kStretch);
}

auto GestureDetector::SetChild(std::shared_ptr<Widget> child) -> GestureDetector& {
  if (!Children().empty()) {
    RemoveChild(Children().front());
  }
  AddChild(std::move(child));
  return *this;
}

auto GestureDetector::SetDragThreshold(float threshold) -> GestureDetector& {
  drag_threshold_ = std::max(0.0F, threshold);
  return *this;
}

auto GestureDetector::SetOnTap(std::function<void()> callback) -> GestureDetector& {
  on_tap_ = std::move(callback);
  return *this;
}

auto GestureDetector::SetOnDragStart(std::function<void()> callback) -> GestureDetector& {
  on_drag_start_ = std::move(callback);
  return *this;
}

auto GestureDetector::SetOnDragUpdate(std::function<void(float delta_x, float delta_y)> callback)
    -> GestureDetector& {
  on_drag_update_ = std::move(callback);
  return *this;
}

auto GestureDetector::SetOnDragEnd(std::function<void()> callback) -> GestureDetector& {
  on_drag_end_ = std::move(callback);
  return *this;
}

auto GestureDetector::OnPointerEvent(const PointerEvent& event) -> bool {
  const Point point{event.x, event.y};
  if (event.action == PointerAction::kDown) {
    if (Bounds().Contains(point)) {
      pressed_ = true;
      dragging_ = false;
      start_x_ = event.x;
      start_y_ = event.y;
      last_x_ = event.x;
      last_y_ = event.y;
    }
    return false;
  }

  if (!pressed_) {
    return false;
  }

  if (event.action == PointerAction::kMove) {
    if (!dragging_) {
      const float dx = event.x - start_x_;
      const float dy = event.y - start_y_;
      if (dx * dx + dy * dy < drag_threshold_ * drag_threshold_) {
        return false;
      }
      dragging_ = true;
      if (on_drag_start_) {
        on_drag_start_();
      }
    }
    const float delta_x = event.x - last_x_;
    const float delta_y = event.y - last_y_;
    last_x_ = event.x;
    last_y_ = event.y;
    if (on_drag_update_) {
      on_drag_update_(delta_x, delta_y);
    }
    return true;
  }

  if (event.action == PointerAction::kUp) {
    const bool was_dragging = dragging_;
    pressed_ = false;
    dragging_ = false;
    if (was_dragging) {
      if (on_drag_end_) {
        on_drag_end_();
      }
      return true;
    }
    if (Bounds().Contains(point) && on_tap_) {
      on_tap_();
      return true;
    }
  }
  return false;
}

}  // namespace lume
