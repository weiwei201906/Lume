module;

#include <algorithm>
#include <cmath>

module lume.widget;

import std;
import lume.core;
import lume.layout;
import lume.render;

namespace lume {
namespace {

auto FocusSlot() -> std::weak_ptr<Widget>& {
  static std::weak_ptr<Widget> focused;
  return focused;
}

auto FocusRawSlot() -> Widget*& {
  static Widget* focused = nullptr;
  return focused;
}

auto ClickTargetSlot() -> Widget*& {
  static Widget* target = nullptr;
  return target;
}

auto SceneGenerationSlot() -> SceneGeneration& {
  static SceneGeneration generation;
  return generation;
}

// Mounted trees in creation order. The compatibility static focus/click
// helpers search it; WidgetTree removes itself in its destructor.
auto TreeRegistry() -> std::vector<WidgetTree*>& {
  static std::vector<WidgetTree*> trees;
  return trees;
}

// True when widget is subtree or one of its descendants. Used by the tree
// lifecycle hooks, which run before parent links are cleared.
auto IsInSubtree(Widget* widget, const Widget* subtree) noexcept -> bool {
  for (Widget* current = widget; current != nullptr; current = current->ParentRaw()) {
    if (current == subtree) {
      return true;
    }
  }
  return false;
}

// Taitank uses NaN for "auto" dimensions and flex basis. Treat two NaNs as the
// same cached value so SetWidth(NaN) after SetWidth(NaN) is a no-op, while a
// real value and auto still differ. Explicit values compare exactly.
auto SameStyleFloat(float left, float right) noexcept -> bool {
  if (std::isnan(left) || std::isnan(right)) {
    return std::isnan(left) && std::isnan(right);
  }
  return left == right;
}

// Intersection of two axis-aligned rects. An empty result has right <= left or
// bottom <= top, which RectsIntersect and the paint traversal treat as empty.
auto IntersectRects(const Rect& left, const Rect& right) noexcept -> Rect {
  const float left_edge = std::max(left.left, right.left);
  const float top_edge = std::max(left.top, right.top);
  const float right_edge = std::min(left.right, right.right);
  const float bottom_edge = std::min(left.bottom, right.bottom);
  if (right_edge <= left_edge || bottom_edge <= top_edge) {
    return Rect{};
  }
  return Rect{left_edge, top_edge, right_edge, bottom_edge};
}

auto RectsIntersect(const Rect& left, const Rect& right) noexcept -> bool {
  return left.left < left.right && left.top < left.bottom && right.left < right.right &&
         right.top < right.bottom && left.left < right.right && right.left < left.right &&
         left.top < right.bottom && right.top < left.bottom;
}

}  // namespace

auto GlobalSceneGeneration() -> SceneGeneration& {
  return SceneGenerationSlot();
}

void MarkPaintDirty() noexcept {
  SceneGenerationSlot().MarkDirty();
}

Widget::Widget() : layout_(std::make_shared<LayoutNode>()) {}

Widget::~Widget() {
  // Notify the owning tree so focus/click/capture do not point into a
  // destroyed subtree. This hook only clears state and marks paint dirty; it
  // does not invoke virtual pointer-cancel hooks on the dying widget.
  if (tree_ != nullptr) {
    tree_->OnSubtreeDestroyed(this);
  }
  // Drop raw detached-slot registrations before the object goes away; a stale
  // pointer would make later identity comparisons ambiguous.
  if (FocusRawSlot() == this) {
    MarkPaintDirty();
    FocusSlot().reset();
    FocusRawSlot() = nullptr;
  }
  if (ClickTargetSlot() == this) {
    ClickTargetSlot() = nullptr;
  }
  // Destroy child layout nodes before this widget's node. Taitank keeps raw
  // child pointers, but it does not touch them during node destruction.
  // Children kept alive elsewhere must not retain a dangling parent_raw_, a
  // cached LayoutNode parent, or a stale owning tree, so detach them first.
  for (const auto& child : children_) {
    layout_->RemoveChild(child->layout_);
    child->AdoptTree(nullptr);
    child->parent_.reset();
    child->parent_raw_ = nullptr;
  }
  children_.clear();
  tree_ = nullptr;
}

auto Widget::AddChild(std::shared_ptr<Widget> child) -> Widget& {
  if (child == nullptr || child.get() == this) {
    return *this;
  }
  // Adding an ancestor as a child would close an ownership cycle. Walk the
  // parent chain from this widget; parent_raw_ is maintained even for trees
  // assembled inside constructors, where weak_from_this() is still empty.
  for (Widget* ancestor = this; ancestor != nullptr; ancestor = ancestor->ParentRaw()) {
    if (ancestor == child.get()) {
      return *this;
    }
  }
  // Re-adding an existing child is a no-op. It must not duplicate the layout
  // child entry; callers that want to reorder remove the child first.
  if (child->parent_raw_ == this) {
    return *this;
  }
  if (layout_ == nullptr || child->layout_ == nullptr) {
    return *this;
  }
  // Insert into the layout tree before touching the widget tree.
  // LayoutNode::InsertChild validates the index, rejects measured parents and
  // layout cycles, and leaves the old parent untouched on failure. Inserting
  // first means a refused insertion leaves the widget tree fully intact, and
  // a successful one lets the old parent's RemoveChild run as a no-op at the
  // layout level while it still drops the widget-level child entry.
  if (!layout_->InsertChild(child->layout_, static_cast<std::uint32_t>(children_.size()))) {
    return *this;
  }
  if (Widget* old_parent = child->parent_raw_) {
    old_parent->RemoveChild(child);
  }
  child->parent_ = weak_from_this();
  child->parent_raw_ = this;
  children_.emplace_back(std::move(child));
  children_.back()->AdoptChildren();
  children_.back()->AdoptTree(tree_);
  if (tree_ != nullptr) {
    tree_->OnSubtreeAttached(children_.back().get());
  }
  MarkNeedsLayout();
  return *this;
}

auto Widget::RemoveChild(const std::shared_ptr<Widget>& child) -> Widget& {
  if (child == nullptr) {
    return *this;
  }
  const auto iterator = std::ranges::find(children_, child);
  if (iterator == children_.end()) {
    return *this;
  }
  // Notify before clearing parent links: the tree walks them to find out
  // whether focus, the click target, or pointer capture live in this subtree.
  if (tree_ != nullptr) {
    tree_->OnSubtreeDetached(child.get());
  }
  layout_->RemoveChild(child->layout_);
  child->parent_.reset();
  child->parent_raw_ = nullptr;
  child->AdoptTree(nullptr);
  children_.erase(iterator);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetBackground(const Color& color) -> Widget& {
  if (color != background_) {
    MarkPaintDirty();
  }
  background_ = color;
  return *this;
}

auto Widget::SetOpacity(float opacity) -> Widget& {
  const float clamped = std::clamp(opacity, 0.0F, 1.0F);
  if (clamped != opacity_) {
    MarkPaintDirty();
  }
  opacity_ = clamped;
  return *this;
}

auto Widget::SetWidth(float width) -> Widget& {
  if (SameStyleFloat(style_width_, width)) {
    return *this;
  }
  style_width_ = width;
  layout_->SetWidth(width);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetHeight(float height) -> Widget& {
  if (SameStyleFloat(style_height_, height)) {
    return *this;
  }
  style_height_ = height;
  layout_->SetHeight(height);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetMinWidth(float width) -> Widget& {
  if (SameStyleFloat(style_min_width_, width)) {
    return *this;
  }
  style_min_width_ = width;
  layout_->SetMinWidth(width);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetMaxWidth(float width) -> Widget& {
  if (SameStyleFloat(style_max_width_, width)) {
    return *this;
  }
  style_max_width_ = width;
  layout_->SetMaxWidth(width);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetMinHeight(float height) -> Widget& {
  if (SameStyleFloat(style_min_height_, height)) {
    return *this;
  }
  style_min_height_ = height;
  layout_->SetMinHeight(height);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetMaxHeight(float height) -> Widget& {
  if (SameStyleFloat(style_max_height_, height)) {
    return *this;
  }
  style_max_height_ = height;
  layout_->SetMaxHeight(height);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetFlexGrow(float grow) -> Widget& {
  if (SameStyleFloat(style_flex_grow_, grow)) {
    return *this;
  }
  style_flex_grow_ = grow;
  layout_->SetFlexGrow(grow);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetFlexShrink(float shrink) -> Widget& {
  if (SameStyleFloat(style_flex_shrink_, shrink)) {
    return *this;
  }
  style_flex_shrink_ = shrink;
  layout_->SetFlexShrink(shrink);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetFlexBasis(float basis) -> Widget& {
  if (SameStyleFloat(style_flex_basis_, basis)) {
    return *this;
  }
  style_flex_basis_ = basis;
  layout_->SetFlexBasis(basis);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetPadding(float padding) -> Widget& {
  if (SameStyleFloat(style_padding_, padding)) {
    return *this;
  }
  style_padding_ = padding;
  layout_->SetPadding(padding);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetMargin(float margin) -> Widget& {
  if (SameStyleFloat(style_margin_, margin)) {
    return *this;
  }
  style_margin_ = margin;
  layout_->SetMargin(margin);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetFlexDirection(FlexDirection direction) -> Widget& {
  if (style_flex_direction_ == direction) {
    return *this;
  }
  style_flex_direction_ = direction;
  layout_->SetFlexDirection(direction);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetFlexWrap(FlexWrap wrap) -> Widget& {
  if (style_flex_wrap_ == wrap) {
    return *this;
  }
  style_flex_wrap_ = wrap;
  layout_->SetFlexWrap(wrap);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetJustifyContent(JustifyContent justify) -> Widget& {
  if (style_justify_content_ == justify) {
    return *this;
  }
  style_justify_content_ = justify;
  layout_->SetJustifyContent(justify);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetAlignItems(AlignItems align) -> Widget& {
  if (style_align_items_ == align) {
    return *this;
  }
  style_align_items_ = align;
  layout_->SetAlignItems(align);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetAlignSelf(AlignItems align) -> Widget& {
  if (style_align_self_.has_value() && *style_align_self_ == align) {
    return *this;
  }
  style_align_self_ = align;
  layout_->SetAlignSelf(align);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetVisible(bool visible) -> Widget& {
  if (visible_ == visible) {
    return *this;
  }
  visible_ = visible;
  layout_->SetVisible(visible);
  // Hiding a subtree ends any focus, click, or capture gesture inside it.
  // State stays mounted: the widget can be shown again without losing State.
  if (!visible_ && tree_ != nullptr) {
    tree_->OnSubtreeHidden(this);
  }
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetClipToBounds(bool clip_to_bounds) -> Widget& {
  if (clip_to_bounds_ == clip_to_bounds) {
    return *this;
  }
  clip_to_bounds_ = clip_to_bounds;
  // Clipping changes only the recorded command stream, never layout geometry
  // or hit-testing, so paint dirty is sufficient.
  MarkPaintDirty();
  return *this;
}

auto Widget::SetOnClick(std::function<void()> callback) -> Widget& {
  on_click_ = std::move(callback);
  return *this;
}

auto Widget::SetFocusable(bool focusable) -> Widget& {
  if (focusable_ == focusable) {
    return *this;
  }
  focusable_ = focusable;
  if (!focusable_) {
    ReleaseFocus();
  }
  return *this;
}

void Widget::RequestFocus() {
  if (!focusable_) {
    return;
  }
  if (tree_ != nullptr) {
    tree_->RequestFocus(this);
    return;
  }
  if (FocusRawSlot() == this) {
    return;
  }
  MarkPaintDirty();
  FocusSlot() = weak_from_this();
  FocusRawSlot() = this;
}

void Widget::ReleaseFocus() {
  if (tree_ != nullptr) {
    if (tree_->IsFocused(this)) {
      tree_->ClearFocus();
    }
    return;
  }
  if (FocusRawSlot() != this) {
    return;
  }
  MarkPaintDirty();
  FocusSlot().reset();
  FocusRawSlot() = nullptr;
}

void Widget::ClearFocus() {
  // Compatibility entry point: clear focus in every mounted tree and in the
  // process-wide detached slot. Mounted callers should use their tree.
  for (WidgetTree* tree : TreeRegistry()) {
    tree->ClearFocus();
  }
  if (FocusRawSlot() == nullptr) {
    return;
  }
  MarkPaintDirty();
  FocusSlot().reset();
  FocusRawSlot() = nullptr;
}

auto Widget::Focused() -> std::shared_ptr<Widget> {
  for (WidgetTree* tree : TreeRegistry()) {
    if (auto focused = tree->Focused(); focused != nullptr) {
      return focused;
    }
  }
  return FocusSlot().lock();
}

auto Widget::IsFocused(const Widget* widget) noexcept -> bool {
  if (widget == nullptr) {
    return false;
  }
  if (widget->tree_ != nullptr) {
    return widget->tree_->IsFocused(widget);
  }
  return FocusRawSlot() == widget;
}

void Widget::SetClickTarget(Widget* widget) noexcept {
  if (widget == nullptr) {
    ClickTargetSlot() = nullptr;
    for (WidgetTree* tree : TreeRegistry()) {
      tree->SetClickTarget(nullptr);
    }
    return;
  }
  if (widget->tree_ != nullptr) {
    // Keep the detached slot from shadowing a tree-owned target.
    ClickTargetSlot() = nullptr;
    widget->tree_->SetClickTarget(widget);
    return;
  }
  ClickTargetSlot() = widget;
}

auto Widget::ClickTarget() noexcept -> Widget* {
  for (WidgetTree* tree : TreeRegistry()) {
    if (Widget* target = tree->ClickTarget(); target != nullptr) {
      return target;
    }
  }
  return ClickTargetSlot();
}

auto Widget::OnKeyEvent(const KeyEvent& /*event*/) -> bool {
  return false;
}

auto Widget::HitTest(const Point& point) -> std::shared_ptr<Widget> {
  Widget* hit = HitTestRaw(point);
  return hit == nullptr ? nullptr : hit->shared_from_this();
}

auto Widget::HitTestRaw(const Point& point) -> Widget* {
  if (!visible_ || !bounds_.Contains(point)) {
    return nullptr;
  }
  for (const auto& child : children_ | std::views::reverse) {
    if (!child->bounds_.Contains(point)) {
      continue;
    }
    if (Widget* hit = child->HitTestRaw(point); hit != nullptr) {
      return hit;
    }
  }
  // A widget that opts out of hit testing (for example a callback-less Button)
  // is transparent: the search falls through to ancestors or earlier siblings.
  return HitTestSelf() ? this : nullptr;
}

auto Widget::OnPointerEvent(const PointerEvent& event) -> bool {
  // The click callback may remove this widget from the tree and drop the last
  // external reference. Pin it for the duration of the call.
  [[maybe_unused]] const auto self = weak_from_this().lock();
  const Point point{event.x, event.y};
  if (event.action == PointerAction::kDown) {
    if (bounds_.Contains(point)) {
      pressed_ = true;
      if (focusable_) {
        RequestFocus();
      }
    }
    return false;
  }
  if (event.action == PointerAction::kUp) {
    const bool was_pressed = pressed_;
    pressed_ = false;
    if (!was_pressed || !bounds_.Contains(point)) {
      return false;
    }
    const bool is_click_target =
        tree_ != nullptr ? tree_->ClickTarget() == this : ClickTargetSlot() == this;
    // Snapshot the callback before invoking it so it may replace on_click_ or
    // destroy this widget. No member is touched after the callback returns.
    auto callback = on_click_;
    if (!is_click_target || !callback) {
      return false;
    }
    callback();
    return true;
  }
  return false;
}

void Widget::OnPointerCancel() {
  pressed_ = false;
}

void Widget::MarkNeedsLayout() {
  // A layout-affecting change can also change painted output, so the paint
  // generation advances even when the layout flag is already set.
  MarkPaintDirty();
  // Taitank caches layouts by constraints and does not observe widget state
  // such as text content or font size. Mark its node dirty so the next pass
  // cannot reuse a stale cached measure/layout result. Style setters mark
  // Taitank dirty themselves, so this is a no-op for most of them.
  if (layout_ != nullptr) {
    layout_->MarkDirty();
  }
  if (layout_dirty_) {
    return;
  }
  layout_dirty_ = true;
  if (parent_raw_ != nullptr) {
    parent_raw_->MarkNeedsLayout();
  }
}

void Widget::Layout(float width, float height) {
  if (layout_ == nullptr) {
    return;
  }
  // Repair parent back-pointers for subtrees assembled inside a constructor,
  // where weak_from_this() is still empty. Adoption is cached, so repeated
  // layout calls below are O(1) when nothing is dirty.
  AdoptChildren();
  if (!layout_dirty_ && width == layout_width_ && height == layout_height_) {
    return;
  }
  layout_->Layout(width, height);
  layout_width_ = width;
  layout_height_ = height;
  layout_dirty_ = false;
  UpdateBounds(0.0F, 0.0F);
}

void Widget::UpdateBounds(float parent_left, float parent_top) {
  const float left = parent_left + layout_->Left();
  const float top = parent_top + layout_->Top();
  bounds_ = Rect::FromOriginSize({left, top}, {layout_->Width(), layout_->Height()});
  layout_dirty_ = false;
  for (const auto& child : children_) {
    child->UpdateBounds(left, top);
  }
}

void Widget::AdoptChildren() {
  if (children_adopted_) {
    return;
  }
  const auto self = weak_from_this();
  if (self.expired()) {
    return;
  }
  children_adopted_ = true;
  for (const auto& child : children_) {
    child->parent_ = self;
    child->parent_raw_ = this;
    child->AdoptChildren();
  }
}

void Widget::AdoptTree(WidgetTree* tree) {
  tree_ = tree;
  // AdoptChildren is cached and only repairs this level's parent links; the
  // loop below propagates the tree association (and adoption) to the whole
  // subtree.
  AdoptChildren();
  for (const auto& child : children_) {
    child->AdoptTree(tree);
  }
}

void Widget::PaintTree(PaintContext& context) const {
  PaintTreeClipped(context, nullptr);
}

void Widget::PaintTreeClipped(PaintContext& context, const Rect* inherited_clip) const {
  if (!visible_ || !context.Visible(bounds_)) {
    return;
  }
  // Everything this widget paints is clipped by any clipped ancestor. If the
  // widget itself clips to bounds, nothing in its subtree can be visible when
  // its bounds miss the inherited clip; otherwise skip only this widget's own
  // paint and keep walking children, which may overflow back into the clip.
  const bool inside_clip = inherited_clip == nullptr || RectsIntersect(bounds_, *inherited_clip);
  if (!inside_clip && clip_to_bounds_) {
    return;
  }
  if (clip_to_bounds_) {
    context.Save();
    context.ClipRect(bounds_);
  }
  if (inside_clip) {
    Paint(context);
  }
  // Children inherit the intersection of all active clips. Passing the clip
  // through non-clipping intermediate widgets is what makes an overflowing
  // grandchild respect the nearest clipped ancestor.
  Rect child_clip;
  const Rect* child_clip_ptr = inherited_clip;
  if (clip_to_bounds_) {
    child_clip = inherited_clip == nullptr ? bounds_ : IntersectRects(*inherited_clip, bounds_);
    child_clip_ptr = &child_clip;
  }
  for (const auto& child : children_) {
    child->PaintTreeClipped(context, child_clip_ptr);
  }
  if (clip_to_bounds_) {
    context.Restore();
  }
}

void Widget::Paint(PaintContext& context) const {
  // A fully transparent background contributes no pixels; skip the command so
  // container widgets do not grow the frame command stream.
  if (background_.alpha <= 0.0F) {
    return;
  }
  if (opacity_ >= 1.0F) {
    context.DrawRect(bounds_, background_);
    return;
  }
  Color color = background_;
  color.alpha *= opacity_;
  if (color.alpha > 0.0F) {
    context.DrawRect(bounds_, color);
  }
}

WidgetTree::WidgetTree() {
  TreeRegistry().push_back(this);
}

WidgetTree::~WidgetTree() {
  Unmount();
  auto& trees = TreeRegistry();
  trees.erase(std::remove(trees.begin(), trees.end(), this), trees.end());
}

void WidgetTree::Mount(std::shared_ptr<Widget> root) {
  Unmount();
  if (root == nullptr) {
    return;
  }
  root_ = std::move(root);
  // Repair Parent() links for trees assembled inside constructors and
  // associate the whole subtree with this tree before any dispatch runs.
  root_->AdoptTree(this);
  MountSubtree(root_.get());
}

void WidgetTree::Unmount() {
  CancelPointer();
  click_target_ = nullptr;
  if (focused_raw_ != nullptr) {
    ClearFocus();
  }
  for (Widget* widget : dirty_) {
    if (widget != nullptr) {
      widget->build_queued_ = false;
    }
  }
  dirty_.clear();
  if (root_ != nullptr) {
    UnmountSubtree(root_.get());
    root_->AdoptTree(nullptr);
    root_.reset();
  }
}

auto WidgetTree::DispatchPointer(const PointerEvent& event) -> bool {
  if (event.action == PointerAction::kDown) {
    // A new down starts a fresh gesture; cancel any gesture still in flight.
    CancelPointer();
    if (root_ == nullptr) {
      return false;
    }
    auto target = root_->HitTest({event.x, event.y});
    if (target == nullptr) {
      return false;
    }
    capture_ = target;
    // The shared_ptr chain is pinned before any callback runs, so a callback
    // may remove the target (or an ancestor) and bubbling still completes
    // safely. The nearest ancestor with a click callback becomes the target.
    auto chain = BuildChain(target);
    for (const auto& widget : chain.View()) {
      if (widget->HasOnClick()) {
        click_target_ = widget.get();
        break;
      }
    }
    bool handled = false;
    for (const auto& widget : chain.View()) {
      if (widget->OnPointerEvent(event)) {
        handled = true;
        break;
      }
    }
    return handled;
  }

  auto target = capture_;
  if (target == nullptr) {
    return false;
  }
  auto chain = BuildChain(target);
  bool handled = false;
  for (const auto& widget : chain.View()) {
    if (widget->OnPointerEvent(event)) {
      handled = true;
      break;
    }
  }
  if (event.action == PointerAction::kUp) {
    // A detach/hide lifecycle hook may have cancelled the gesture while a
    // callback was running and already cleared the capture. Only cancel when
    // the gesture is still live; clear state before invoking cancel hooks so
    // no tree member is read after they run.
    if (capture_ != nullptr) {
      click_target_ = nullptr;
      capture_.reset();
      for (const auto& widget : chain.View()) {
        widget->OnPointerCancel();
      }
    } else {
      click_target_ = nullptr;
    }
  }
  return handled;
}

auto WidgetTree::DispatchKey(const KeyEvent& event) -> bool {
  // Pin the focused widget: a key callback may clear focus, remove the widget,
  // or replace it in the tree. No tree member is touched after the callback.
  auto target = focused_.lock();
  if (target == nullptr) {
    return false;
  }
  return target->OnKeyEvent(event);
}

void WidgetTree::RequestFocus(Widget* widget) {
  if (widget == nullptr || !widget->focusable_ || widget->tree_ != this) {
    return;
  }
  if (focused_raw_ == widget) {
    return;
  }
  MarkPaintDirty();
  focused_ = widget->weak_from_this();
  focused_raw_ = widget;
}

void WidgetTree::ClearFocus() {
  if (focused_raw_ == nullptr) {
    return;
  }
  MarkPaintDirty();
  focused_.reset();
  focused_raw_ = nullptr;
}

auto WidgetTree::Focused() const noexcept -> std::shared_ptr<Widget> {
  if (focused_raw_ == nullptr) {
    return nullptr;
  }
  return focused_.lock();
}

auto WidgetTree::IsFocused(const Widget* widget) const noexcept -> bool {
  return widget != nullptr && focused_raw_ == widget;
}

void WidgetTree::SetClickTarget(Widget* widget) noexcept {
  click_target_ = widget;
}

auto WidgetTree::ClickTarget() const noexcept -> Widget* {
  return click_target_;
}

auto WidgetTree::PointerCapture() const noexcept -> std::shared_ptr<Widget> {
  return capture_;
}

void WidgetTree::OnSubtreeDetached(Widget* subtree) {
  if (subtree == nullptr) {
    return;
  }
  if (IsInSubtree(focused_raw_, subtree)) {
    ClearFocus();
  }
  if (capture_ != nullptr && IsInSubtree(capture_.get(), subtree)) {
    // Removing the captured target aborts the gesture. Clear tree state before
    // running cancel hooks on the pinned chain.
    auto chain = BuildChain(capture_);
    capture_.reset();
    click_target_ = nullptr;
    for (const auto& widget : chain.View()) {
      widget->OnPointerCancel();
    }
  }
  if (IsInSubtree(click_target_, subtree)) {
    click_target_ = nullptr;
  }
  DiscardQueuedSubtree(subtree);
  UnmountSubtree(subtree);
}

void WidgetTree::OnSubtreeDestroyed(Widget* subtree) {
  if (subtree == nullptr) {
    return;
  }
  if (IsInSubtree(focused_raw_, subtree)) {
    ClearFocus();
  }
  if (capture_ != nullptr && IsInSubtree(capture_.get(), subtree)) {
    capture_.reset();
    click_target_ = nullptr;
  }
  if (IsInSubtree(click_target_, subtree)) {
    click_target_ = nullptr;
  }
  DiscardQueuedSubtree(subtree);
  UnmountSubtree(subtree);
}

void WidgetTree::OnSubtreeHidden(Widget* subtree) {
  if (subtree == nullptr) {
    return;
  }
  if (IsInSubtree(focused_raw_, subtree)) {
    ClearFocus();
  }
  if (capture_ != nullptr && IsInSubtree(capture_.get(), subtree)) {
    auto chain = BuildChain(capture_);
    capture_.reset();
    click_target_ = nullptr;
    for (const auto& widget : chain.View()) {
      widget->OnPointerCancel();
    }
  }
  if (IsInSubtree(click_target_, subtree)) {
    click_target_ = nullptr;
  }
}

void WidgetTree::OnSubtreeAttached(Widget* subtree) {
  if (subtree == nullptr || subtree->tree_ != this) {
    return;
  }
  MountSubtree(subtree);
}

void WidgetTree::MountSubtree(Widget* widget) {
  if (widget == nullptr || widget->tree_ != this) {
    return;
  }
  // OnMount may add a built child; AddChild calls OnSubtreeAttached which
  // mounts that child immediately. The loop below revisits it, and Buildable
  // mount hooks are idempotent.
  widget->OnMount();
  for (std::size_t index = 0; index < widget->children_.size(); ++index) {
    MountSubtree(widget->children_[index].get());
  }
}

void WidgetTree::UnmountSubtree(Widget* widget) {
  if (widget == nullptr || widget->tree_ != this) {
    return;
  }
  for (std::size_t index = 0; index < widget->children_.size(); ++index) {
    UnmountSubtree(widget->children_[index].get());
  }
  widget->OnUnmount();
}

auto WidgetTree::Build() -> std::size_t {
  // Snapshot the pass: nodes marked while this pass runs (for example SetState
  // from inside Build) wait for the next call. The cap keeps a pathological
  // Build loop from stalling the UI thread; deferred nodes stay queued.
  static constexpr std::size_t kMaxBuildsPerPass = 1024;
  const std::size_t pass = std::min(dirty_.size(), kMaxBuildsPerPass);
  std::size_t built = 0;
  for (std::size_t index = 0; index < pass; ++index) {
    Widget* widget = dirty_.front();
    dirty_.pop_front();
    if (widget == nullptr) {
      continue;
    }
    // Clear the marker before the build runs so SetState inside BuildWidget
    // queues the widget again for the next pass instead of being deduplicated.
    widget->build_queued_ = false;
    if (widget->tree_ != this || !widget->IsBuildDirty()) {
      continue;
    }
    widget->BuildDirty();
    ++built;
  }
  return built;
}

void WidgetTree::MarkNeedsBuild(Widget* widget) {
  if (widget == nullptr || widget->tree_ != this) {
    return;
  }
  // The per-widget marker makes duplicate detection O(1) and keeps repeated
  // SetState calls from rescanning the queue.
  if (widget->build_queued_) {
    return;
  }
  dirty_.push_back(widget);
  widget->build_queued_ = true;
  MarkPaintDirty();
}

void WidgetTree::DiscardQueuedSubtree(Widget* subtree) {
  dirty_.erase(std::remove_if(dirty_.begin(), dirty_.end(),
                              [subtree](Widget* widget) {
                                if (widget == nullptr) {
                                  return true;
                                }
                                if (!IsInSubtree(widget, subtree)) {
                                  return false;
                                }
                                widget->build_queued_ = false;
                                return true;
                              }),
               dirty_.end());
}

void WidgetTree::CancelPointer() {
  if (capture_ == nullptr) {
    return;
  }
  auto chain = BuildChain(capture_);
  capture_.reset();
  click_target_ = nullptr;
  for (const auto& widget : chain.View()) {
    widget->OnPointerCancel();
  }
}

void WidgetTree::PinnedChain::Push(const std::shared_ptr<Widget>& widget) {
  if (overflow_.empty() && inline_size_ < kInlineCapacity) {
    inline_storage_.at(inline_size_) = widget;
    ++inline_size_;
    return;
  }
  if (overflow_.empty()) {
    // First spill: move the pinned inline entries into the vector so they keep
    // pinning the same widgets. Reserve room for a typical deeper chain so the
    // fallback grows once.
    overflow_.reserve(kInlineCapacity * 2);
    for (std::size_t index = 0; index < inline_size_; ++index) {
      overflow_.push_back(std::move(inline_storage_.at(index)));
    }
    inline_size_ = 0;
  }
  overflow_.push_back(widget);
}

auto WidgetTree::PinnedChain::View() const noexcept -> std::span<const std::shared_ptr<Widget>> {
  if (!overflow_.empty()) {
    return overflow_;
  }
  return {inline_storage_.data(), inline_size_};
}

auto WidgetTree::BuildChain(const std::shared_ptr<Widget>& target) const -> PinnedChain {
  PinnedChain chain;
  // A mounted tree owns every widget on the path and Mount repaired its weak
  // parent links, so Parent() is always valid here.
  for (auto current = target; current != nullptr; current = current->Parent()) {
    chain.Push(current);
  }
  return chain;
}

void Widget::OnMount() {}

void Widget::OnUnmount() {}

void Widget::BuildDirty() {}

auto Widget::IsBuildDirty() const noexcept -> bool {
  return false;
}

auto Widget::Apply(const Options& options) -> Widget& {
  if (options.width.has_value()) {
    SetWidth(*options.width);
  }
  if (options.height.has_value()) {
    SetHeight(*options.height);
  }
  if (options.min_width.has_value()) {
    SetMinWidth(*options.min_width);
  }
  if (options.max_width.has_value()) {
    SetMaxWidth(*options.max_width);
  }
  if (options.min_height.has_value()) {
    SetMinHeight(*options.min_height);
  }
  if (options.max_height.has_value()) {
    SetMaxHeight(*options.max_height);
  }
  if (options.flex_grow.has_value()) {
    SetFlexGrow(*options.flex_grow);
  }
  if (options.flex_shrink.has_value()) {
    SetFlexShrink(*options.flex_shrink);
  }
  if (options.flex_basis.has_value()) {
    SetFlexBasis(*options.flex_basis);
  }
  if (options.padding.has_value()) {
    SetPadding(*options.padding);
  }
  if (options.margin.has_value()) {
    SetMargin(*options.margin);
  }
  if (options.flex_direction.has_value()) {
    SetFlexDirection(*options.flex_direction);
  }
  if (options.flex_wrap.has_value()) {
    SetFlexWrap(*options.flex_wrap);
  }
  if (options.justify_content.has_value()) {
    SetJustifyContent(*options.justify_content);
  }
  if (options.align_items.has_value()) {
    SetAlignItems(*options.align_items);
  }
  if (options.align_self.has_value()) {
    SetAlignSelf(*options.align_self);
  }
  if (options.visible.has_value()) {
    SetVisible(*options.visible);
  }
  if (options.focusable.has_value()) {
    SetFocusable(*options.focusable);
  }
  if (options.clip_to_bounds.has_value()) {
    SetClipToBounds(*options.clip_to_bounds);
  }
  if (options.background.has_value()) {
    SetBackground(*options.background);
  }
  if (options.opacity.has_value()) {
    SetOpacity(*options.opacity);
  }
  if (options.on_click.has_value()) {
    SetOnClick(*options.on_click);
  }
  return *this;
}

auto Widget::Options::Build() const -> std::shared_ptr<Widget> {
  auto widget = std::make_shared<Widget>();
  widget->Apply(*this);
  for (const auto& child : children) {
    widget->AddChild(child);
  }
  return widget;
}

BuildableWidget::~BuildableWidget() = default;

auto BuildableWidget::SetBuiltChild(std::shared_ptr<Widget> child) -> BuildableWidget& {
  if (child == built_) {
    return *this;
  }
  if (child != nullptr) {
    if (child.get() == this) {
      return *this;
    }
    // Never steal a node from another live parent or close an ancestor cycle.
    for (Widget* ancestor = this; ancestor != nullptr; ancestor = ancestor->ParentRaw()) {
      if (ancestor == child.get()) {
        return *this;
      }
    }
    if (child->ParentRaw() != nullptr && child->ParentRaw() != this) {
      return *this;
    }
  }
  if (built_ != nullptr) {
    RemoveChild(built_);
    built_.reset();
  }
  if (child != nullptr) {
    AddChild(child);
    if (child->ParentRaw() == this) {
      built_ = std::move(child);
    }
  }
  return *this;
}

void BuildableWidget::MarkNeedsBuild() {
  if (building_) {
    rebuild_requested_ = true;
    return;
  }
  dirty_ = true;
  if (tree_ != nullptr) {
    tree_->MarkNeedsBuild(this);
  } else {
    MarkPaintDirty();
  }
}

void BuildableWidget::OnMount() {
  if (mounted_) {
    return;
  }
  mounted_ = true;
  BuildNow();
}

void BuildableWidget::OnUnmount() {
  if (!mounted_) {
    return;
  }
  mounted_ = false;
  dirty_ = false;
  rebuild_requested_ = false;
  if (built_ != nullptr) {
    SetBuiltChild(nullptr);
  }
}

void BuildableWidget::BuildDirty() {
  if (!mounted_ || !dirty_) {
    return;
  }
  BuildNow();
}

void BuildableWidget::BuildNow() {
  if (building_) {
    return;
  }
  building_ = true;
  dirty_ = false;
  rebuild_requested_ = false;
  auto child = BuildWidget();
  SetBuiltChild(std::move(child));
  building_ = false;
  if (rebuild_requested_) {
    rebuild_requested_ = false;
    dirty_ = true;
    if (tree_ != nullptr) {
      tree_->MarkNeedsBuild(this);
    } else {
      MarkPaintDirty();
    }
  }
}

void StateBase::SetState() {
  if (!mounted_ || owner_ == nullptr || owner_->tree_ == nullptr) {
    return;
  }
  owner_->RequestBuild();
}

StatefulWidget::~StatefulWidget() {
  if (state_ != nullptr) {
    state_->mounted_ = false;
    state_->tree_ = nullptr;
    state_->Dispose();
    state_.reset();
  }
}

void StatefulWidget::OnMount() {
  if (IsMounted()) {
    return;
  }
  state_ = CreateState();
  if (state_ != nullptr) {
    state_->owner_ = this;
    state_->tree_ = tree_;
    state_->mounted_ = true;
    state_->InitState();
  }
  BuildableWidget::OnMount();
}

void StatefulWidget::OnUnmount() {
  if (!IsMounted()) {
    return;
  }
  if (state_ != nullptr) {
    state_->mounted_ = false;
    state_->tree_ = nullptr;
    state_->Dispose();
    state_.reset();
  }
  BuildableWidget::OnUnmount();
}

auto StatefulWidget::BuildWidget() -> std::shared_ptr<Widget> {
  if (state_ == nullptr) {
    return nullptr;
  }
  return state_->BuildWidget();
}

void StatefulWidget::RequestBuild() {
  if (IsMounted()) {
    MarkNeedsBuild();
  }
}

auto WidgetRegistry::Instance() -> WidgetRegistry& {
  static WidgetRegistry registry;
  return registry;
}

auto WidgetRegistry::Register(std::string name, Factory factory) -> WidgetRegistry& {
  factories_.insert_or_assign(std::move(name), std::move(factory));
  return *this;
}

auto WidgetRegistry::RegisterIfAbsent(std::string name, Factory factory) -> WidgetRegistry& {
  factories_.try_emplace(std::move(name), std::move(factory));
  return *this;
}

auto WidgetRegistry::Create(std::string_view name) const -> std::shared_ptr<Widget> {
  const auto iterator = factories_.find(name);
  if (iterator == factories_.end() || !iterator->second) {
    return nullptr;
  }
  return iterator->second();
}

auto WidgetRegistry::Contains(std::string_view name) const -> bool {
  return factories_.find(name) != factories_.end();
}

}  // namespace lume
