module;

module lume.widget.scroll_view;

import std;
import lume.core;
import lume.layout;
import lume.render;
import lume.widget;

namespace lume {

ScrollView::ScrollView() {
  SetFlexDirection(FlexDirection::kColumn);
  // Taitank's scroll overflow measures the children without the parent's
  // main-axis height bound. In a column that gives each child its natural
  // height while this widget still keeps the definite viewport height.
  LayoutNodeRef()->SetOverflow(Overflow::kScroll);
  SetClipToBounds(true);
}

auto ScrollView::SetChild(std::shared_ptr<Widget> child) -> ScrollView& {
  if (Children().size() == 1 && Children().front() == child) {
    return *this;
  }
  // Copy first: RemoveChild mutates Children() while walking.
  const std::vector<std::shared_ptr<Widget>> existing = Children();
  for (auto iterator = existing.rbegin(); iterator != existing.rend(); ++iterator) {
    RemoveChild(*iterator);
  }
  if (child != nullptr) {
    AddChild(std::move(child));
  }
  return *this;
}

auto ScrollView::Child() const noexcept -> std::shared_ptr<Widget> {
  return Children().empty() ? nullptr : Children().front();
}

auto ScrollView::ContentHeight() const noexcept -> float {
  float bottom = 0.0F;
  for (const auto& child : Children()) {
    if (child == nullptr) {
      continue;
    }
    const Rect rect = ChildLayoutRect(*child);
    if (std::isfinite(rect.bottom) && rect.bottom > bottom) {
      bottom = rect.bottom;
    }
  }
  return bottom;
}

auto ScrollView::MaxScrollOffset() const noexcept -> float {
  const float viewport = Bounds().Height();
  if (!std::isfinite(viewport) || viewport <= 0.0F) {
    return 0.0F;
  }
  return std::max(0.0F, ContentHeight() - viewport);
}

auto ScrollView::SetScrollOffset(float offset) -> ScrollView& {
  if (!std::isfinite(offset)) {
    return *this;
  }
  const float clamped = std::clamp(offset, 0.0F, MaxScrollOffset());
  if (clamped != scroll_offset_) {
    scroll_offset_ = clamped;
    MarkNeedsLayout();
  }
  return *this;
}

auto ScrollView::ScrollBy(float delta) -> ScrollView& {
  if (!std::isfinite(delta)) {
    return *this;
  }
  return SetScrollOffset(scroll_offset_ + delta);
}

auto ScrollView::SetDragThreshold(float threshold) -> ScrollView& {
  if (std::isfinite(threshold) && threshold >= 0.0F) {
    drag_threshold_ = threshold;
  }
  return *this;
}

auto ScrollView::TypeId() const noexcept -> const void* {
  return TypeTag<ScrollView>();
}

auto ScrollView::ChildContentOffset() const noexcept -> Point {
  return Point{0.0F, -scroll_offset_};
}

void ScrollView::BeforeChildrenLayout() noexcept {
  // Content or viewport height may have changed (new rows, a resize, a
  // smaller text run). Clamp before the children's bounds are recomputed so
  // this pass already uses the valid offset.
  const float max_offset = MaxScrollOffset();
  if (scroll_offset_ > max_offset) {
    scroll_offset_ = max_offset;
  } else if (scroll_offset_ < 0.0F) {
    scroll_offset_ = 0.0F;
  }
}

auto ScrollView::OnPointerEvent(const PointerEvent& event) -> bool {
  if (event.action == PointerAction::kDown) {
    if (tracking_) {
      return false;
    }
    tracking_ = true;
    dragging_ = false;
    pointer_id_ = event.pointer_id;
    drag_start_y_ = event.y;
    drag_start_offset_ = scroll_offset_;
    return false;
  }
  if (!tracking_ || event.pointer_id != pointer_id_) {
    return false;
  }
  if (event.action == PointerAction::kMove) {
    if (!dragging_) {
      if (std::fabs(event.y - drag_start_y_) < drag_threshold_) {
        return false;
      }
      dragging_ = true;
      // A drag is not a tap. Clear only the pending click target; capture is
      // kept so the remaining move/up events still reach this widget.
      if (Tree() != nullptr) {
        Tree()->SetClickTarget(event.pointer_id, nullptr);
      }
    }
    SetScrollOffset(drag_start_offset_ + (drag_start_y_ - event.y));
    return true;
  }
  if (event.action == PointerAction::kUp) {
    const bool was_dragging = dragging_;
    tracking_ = false;
    dragging_ = false;
    return was_dragging;
  }
  return false;
}

void ScrollView::OnPointerCancel() {
  tracking_ = false;
  dragging_ = false;
}

void ScrollView::OnPointerCancel(const PointerEvent& event) {
  if (tracking_ && event.pointer_id == pointer_id_) {
    OnPointerCancel();
  }
}

auto ScrollView::Build(Widget::Options options) -> std::shared_ptr<ScrollView> {
  auto widget = std::make_shared<ScrollView>();
  widget->Apply(options);
  for (const auto& child : options.children) {
    widget->AddChild(child);
  }
  return widget;
}

}  // namespace lume
