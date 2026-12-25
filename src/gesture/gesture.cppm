// Gesture detectors built on the pointer-event stream. A detector is a widget
// so it participates in hit testing and receives bubbled events from its child.
export module lume.gesture;

import std;
import lume.core;
import lume.widget;

export namespace lume {

class GestureDetector : public Widget {
 public:
  GestureDetector();

  auto SetChild(std::shared_ptr<Widget> child) -> GestureDetector&;
  auto SetDragThreshold(float threshold) -> GestureDetector&;
  auto SetOnTap(std::function<void()> callback) -> GestureDetector&;
  auto SetOnDragStart(std::function<void()> callback) -> GestureDetector&;
  auto SetOnDragUpdate(std::function<void(float delta_x, float delta_y)> callback)
      -> GestureDetector&;
  auto SetOnDragEnd(std::function<void()> callback) -> GestureDetector&;

  // RTTI-free reconciliation identity for GestureDetector; see Widget::TypeId().
  [[nodiscard]] auto TypeId() const noexcept -> const void* override;

  auto OnPointerEvent(const PointerEvent& event) -> bool override;
  // Cancels an in-flight tap or drag without invoking on_tap or on_drag_end.
  void OnPointerCancel() override;
  // Ignores cancels for pointers this detector is not tracking.
  void OnPointerCancel(const PointerEvent& event) override;

 protected:
  // Copies the drag threshold onto a retained detector when a parent rebuild
  // reuses it; the child is reconciled declaratively. Callbacks are not copied:
  // they belong to the retained detector (a fresh shell's `[this]` callback
  // must never outlive the shell), so install them on the retained object.
  void UpdateFrom(const Widget& next) override;
  void CollectSemantics(SemanticsNode& node) const override;

 private:
  std::function<void()> on_tap_;
  std::function<void()> on_drag_start_;
  std::function<void(float, float)> on_drag_update_;
  std::function<void()> on_drag_end_;
  float start_x_ = 0.0F;
  float start_y_ = 0.0F;
  float last_x_ = 0.0F;
  float last_y_ = 0.0F;
  float drag_threshold_ = 6.0F;
  bool pressed_ = false;
  bool dragging_ = false;
  // A detector tracks at most one pointer at a time: the id of the pointer
  // that pressed it. Events for other pointers are ignored, so two detectors
  // can own two simultaneous drags without interfering.
  std::uint32_t pointer_id_ = 0;
};

}  // namespace lume
