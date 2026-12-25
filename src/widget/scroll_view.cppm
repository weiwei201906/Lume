// Vertical scroll container. Taitank measures the children without a
// main-axis height bound while the ScrollView keeps its own viewport height;
// the widget clips to the viewport and applies -ScrollOffset() to the
// children's absolute bounds so paint, semantics, and hit testing all follow
// the same shifted geometry.
export module lume.widget.scroll_view;

import std;
import lume.core;
import lume.layout;
import lume.render;
import lume.widget;

export namespace lume {

class ScrollView : public Widget {
 public:
  ScrollView();

  // Replaces every child with `child` as the single content. Passing nullptr
  // clears the content.
  auto SetChild(std::shared_ptr<Widget> child) -> ScrollView&;
  [[nodiscard]] auto Child() const noexcept -> std::shared_ptr<Widget>;

  // Vertical scroll offset in logical DIPs, clamped to [0, MaxScrollOffset()].
  // Setting a different value dirties layout so the children's shifted bounds
  // are refreshed without changing Taitank's relative layout.
  auto SetScrollOffset(float offset) -> ScrollView&;
  auto ScrollBy(float delta) -> ScrollView&;

  [[nodiscard]] auto ScrollOffset() const noexcept -> float {
    return scroll_offset_;
  }

  // Total height of the children's laid-out content in logical DIPs.
  [[nodiscard]] auto ContentHeight() const noexcept -> float;
  // Maximum valid offset: max(0, ContentHeight() - viewport height).
  [[nodiscard]] auto MaxScrollOffset() const noexcept -> float;

  // Drag-to-scroll distance threshold in logical DIPs (default 6). Once a
  // pressed pointer moves past it, the pending click target for that pointer
  // is cleared and further vertical motion scrolls the content.
  auto SetDragThreshold(float threshold) -> ScrollView&;

  // RTTI-free reconciliation identity for ScrollView; see Widget::TypeId().
  [[nodiscard]] auto TypeId() const noexcept -> const void* override;

  auto OnPointerEvent(const PointerEvent& event) -> bool override;
  void OnPointerCancel() override;
  void OnPointerCancel(const PointerEvent& event) override;

  // Applies the base options, then attaches the configured children as the
  // scrollable content (the same way Column::Build does).
  [[nodiscard]] static auto Build(Widget::Options options = {}) -> std::shared_ptr<ScrollView>;

 protected:
  [[nodiscard]] auto ChildContentOffset() const noexcept -> Point override;
  void BeforeChildrenLayout() noexcept override;

 private:
  float scroll_offset_ = 0.0F;
  float drag_threshold_ = 6.0F;
  float drag_start_y_ = 0.0F;
  float drag_start_offset_ = 0.0F;
  std::uint32_t pointer_id_ = 0;
  bool tracking_ = false;
  bool dragging_ = false;
};

}  // namespace lume
