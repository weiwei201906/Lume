module;

#include <algorithm>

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

}  // namespace

auto GlobalSceneGeneration() -> SceneGeneration& {
  return SceneGenerationSlot();
}

void MarkPaintDirty() noexcept {
  SceneGenerationSlot().MarkDirty();
}

Widget::Widget() : layout_(std::make_shared<LayoutNode>()) {}

Widget::~Widget() {
  // Drop raw focus/click registrations before the object goes away; a stale
  // pointer would make later identity comparisons ambiguous.
  if (FocusRawSlot() == this) {
    ClearFocus();
  }
  if (ClickTargetSlot() == this) {
    ClickTargetSlot() = nullptr;
  }
  // Destroy child layout nodes before this widget's node. Taitank keeps raw
  // child pointers, but it does not touch them during node destruction.
  // Children kept alive elsewhere must not retain a dangling parent_raw_ or a
  // cached LayoutNode parent, so detach them from this layout first.
  for (const auto& child : children_) {
    layout_->RemoveChild(child->layout_);
    child->parent_.reset();
    child->parent_raw_ = nullptr;
  }
  children_.clear();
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
  layout_->RemoveChild(child->layout_);
  child->parent_.reset();
  child->parent_raw_ = nullptr;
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
  layout_->SetWidth(width);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetHeight(float height) -> Widget& {
  layout_->SetHeight(height);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetMinWidth(float width) -> Widget& {
  layout_->SetMinWidth(width);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetMaxWidth(float width) -> Widget& {
  layout_->SetMaxWidth(width);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetMinHeight(float height) -> Widget& {
  layout_->SetMinHeight(height);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetMaxHeight(float height) -> Widget& {
  layout_->SetMaxHeight(height);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetFlexGrow(float grow) -> Widget& {
  layout_->SetFlexGrow(grow);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetFlexShrink(float shrink) -> Widget& {
  layout_->SetFlexShrink(shrink);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetFlexBasis(float basis) -> Widget& {
  layout_->SetFlexBasis(basis);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetPadding(float padding) -> Widget& {
  layout_->SetPadding(padding);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetMargin(float margin) -> Widget& {
  layout_->SetMargin(margin);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetFlexDirection(FlexDirection direction) -> Widget& {
  layout_->SetFlexDirection(direction);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetFlexWrap(FlexWrap wrap) -> Widget& {
  layout_->SetFlexWrap(wrap);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetJustifyContent(JustifyContent justify) -> Widget& {
  layout_->SetJustifyContent(justify);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetAlignItems(AlignItems align) -> Widget& {
  layout_->SetAlignItems(align);
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetAlignSelf(AlignItems align) -> Widget& {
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
  MarkNeedsLayout();
  return *this;
}

auto Widget::SetOnClick(std::function<void()> callback) -> Widget& {
  on_click_ = std::move(callback);
  return *this;
}

auto Widget::SetFocusable(bool focusable) -> Widget& {
  focusable_ = focusable;
  if (!focusable_ && FocusRawSlot() == this) {
    ClearFocus();
  }
  return *this;
}

void Widget::RequestFocus() {
  if (!focusable_ || FocusRawSlot() == this) {
    return;
  }
  MarkPaintDirty();
  FocusSlot() = weak_from_this();
  FocusRawSlot() = this;
}

void Widget::ClearFocus() {
  if (FocusRawSlot() == nullptr) {
    return;
  }
  MarkPaintDirty();
  FocusSlot().reset();
  FocusRawSlot() = nullptr;
}

auto Widget::Focused() -> std::shared_ptr<Widget> {
  return FocusSlot().lock();
}

auto Widget::IsFocused(const Widget* widget) noexcept -> bool {
  return widget != nullptr && FocusRawSlot() == widget;
}

void Widget::SetClickTarget(Widget* widget) noexcept {
  ClickTargetSlot() = widget;
}

auto Widget::ClickTarget() noexcept -> Widget* {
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
  return this;
}

auto Widget::OnPointerEvent(const PointerEvent& event) -> bool {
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
    if (was_pressed && bounds_.Contains(point) && on_click_ && ClickTargetSlot() == this) {
      on_click_();
      return true;
    }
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

void Widget::PaintTree(PaintContext& context) const {
  if (!visible_ || !context.Visible(bounds_)) {
    return;
  }
  Paint(context);
  for (const auto& child : children_) {
    child->PaintTree(context);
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
