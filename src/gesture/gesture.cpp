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

void GestureDetector::UpdateFrom(const Widget& next) {
  const auto& source = static_cast<const GestureDetector&>(next);
  Widget::UpdateFrom(source);
  drag_threshold_ = source.drag_threshold_;
  on_tap_ = source.on_tap_;
  on_drag_start_ = source.on_drag_start_;
  on_drag_update_ = source.on_drag_update_;
  on_drag_end_ = source.on_drag_end_;
}

auto GestureDetector::OnPointerEvent(const PointerEvent& event) -> bool {
  // Callbacks may replace themselves, remove this detector from the tree, or
  // drop the last external reference. Pin it for the call and snapshot every
  // callback before invoking one so nothing touches a member afterwards.
  [[maybe_unused]] const auto self = weak_from_this().lock();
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
      const float delta_x = event.x - last_x_;
      const float delta_y = event.y - last_y_;
      last_x_ = event.x;
      last_y_ = event.y;
      // The drag start may replace the update callback; snapshot both up front
      // so this event still runs the callbacks that were installed when it
      // arrived.
      auto on_start = on_drag_start_;
      auto on_update = on_drag_update_;
      if (on_start) {
        on_start();
      }
      if (on_update) {
        on_update(delta_x, delta_y);
      }
      return true;
    }
    const float delta_x = event.x - last_x_;
    const float delta_y = event.y - last_y_;
    last_x_ = event.x;
    last_y_ = event.y;
    auto on_update = on_drag_update_;
    if (on_update) {
      on_update(delta_x, delta_y);
    }
    return true;
  }

  if (event.action == PointerAction::kUp) {
    const bool was_dragging = dragging_;
    pressed_ = false;
    dragging_ = false;
    if (was_dragging) {
      auto on_end = on_drag_end_;
      if (on_end) {
        on_end();
      }
      return true;
    }
    if (Bounds().Contains(point)) {
      auto on_tap = on_tap_;
      if (on_tap) {
        on_tap();
        return true;
      }
    }
  }
  return false;
}

}  // namespace lume
