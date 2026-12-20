module;

#include <algorithm>
#include <cstddef>

#include "taitank.h"

module lume.layout;

import std;
import lume.core;

namespace lume {
namespace {

auto ToTaitankDirection(FlexDirection direction) -> taitank::FlexDirection {
  switch (direction) {
    case FlexDirection::kRow:
      return taitank::FLEX_DIRECTION_ROW;
    case FlexDirection::kColumn:
      return taitank::FLEX_DIRECTION_COLUMN;
    case FlexDirection::kRowReverse:
      return taitank::FLEX_DIRECTION_ROW_REVERSE;
    case FlexDirection::kColumnReverse:
      // COLUNM is Taitank's spelling; keep it to match the upstream enum.
      return taitank::FLEX_DIRECTION_COLUNM_REVERSE;
  }
  return taitank::FLEX_DIRECTION_COLUMN;
}

auto ToTaitankJustify(JustifyContent justify) -> taitank::FlexAlign {
  switch (justify) {
    case JustifyContent::kStart:
      return taitank::FLEX_ALIGN_START;
    case JustifyContent::kCenter:
      return taitank::FLEX_ALIGN_CENTER;
    case JustifyContent::kEnd:
      return taitank::FLEX_ALIGN_END;
    case JustifyContent::kSpaceBetween:
      return taitank::FLEX_ALIGN_SPACE_BETWEEN;
    case JustifyContent::kSpaceAround:
      return taitank::FLEX_ALIGN_SPACE_AROUND;
  }
  return taitank::FLEX_ALIGN_START;
}

auto ToTaitankAlign(AlignItems align) -> taitank::FlexAlign {
  switch (align) {
    case AlignItems::kStart:
      return taitank::FLEX_ALIGN_START;
    case AlignItems::kCenter:
      return taitank::FLEX_ALIGN_CENTER;
    case AlignItems::kEnd:
      return taitank::FLEX_ALIGN_END;
    case AlignItems::kStretch:
      return taitank::FLEX_ALIGN_STRETCH;
  }
  return taitank::FLEX_ALIGN_STRETCH;
}

auto ToTaitankWrap(FlexWrap wrap) -> taitank::FlexWrapMode {
  switch (wrap) {
    case FlexWrap::kNoWrap:
      return taitank::FLEX_NO_WRAP;
    case FlexWrap::kWrap:
      return taitank::FLEX_WRAP;
    case FlexWrap::kWrapReverse:
      return taitank::FLEX_WRAP_REVERSE;
  }
  return taitank::FLEX_NO_WRAP;
}

}  // namespace

struct LayoutNode::Impl {
  taitank::TaitankNodeRef node = nullptr;
  // Back-pointer to the owning LayoutNode for the Parent() query.
  LayoutNode* owner = nullptr;
  Impl* parent = nullptr;
  // Direct children in Taitank order. Taitank keeps its own child list, but
  // its nodes expose no parent bookkeeping of their own, so this vector is the
  // authority for Parent(), ChildCount(), cycle checks, and detach-on-destroy.
  std::vector<Impl*> children;
  MeasureFunction measure;
  bool measure_enabled = false;

  static auto MeasureTrampoline(taitank::TaitankNodeRef node, float width,
                                taitank::MeasureMode width_mode, float height,
                                taitank::MeasureMode height_mode, void* /*context*/)
      -> taitank::TaitankSize {
    auto* impl = static_cast<Impl*>(taitank::GetContext(node));
    if (impl == nullptr || !impl->measure) {
      return taitank::TaitankSize{0.0F, 0.0F};
    }

    constexpr float kUnbounded = std::numeric_limits<float>::infinity();
    const float max_width = width_mode == taitank::MEASURE_MODE_UNDEFINED ? kUnbounded : width;
    const float max_height = height_mode == taitank::MEASURE_MODE_UNDEFINED ? kUnbounded : height;
    const Size size = impl->measure(max_width, max_height);
    return taitank::TaitankSize{size.width, size.height};
  }
};

LayoutNode::LayoutNode() : impl_(std::make_unique<Impl>()) {
  impl_->owner = this;
  impl_->node = taitank::NodeCreate();
  // LayoutNode is non-movable, so the context pointer remains valid.
  taitank::SetContext(impl_->node, impl_.get());
}

LayoutNode::~LayoutNode() {
  if (impl_ == nullptr) {
    return;
  }
  // Detach from the parent first so its child list never holds a dangling
  // Impl*. Removing from Taitank before NodeFree also keeps the Taitank node
  // out of the parent's raw child vector.
  if (Impl* parent = impl_->parent) {
    (void)taitank::RemoveChild(parent->node, impl_->node);
    const auto iterator = std::ranges::find(parent->children, impl_.get());
    if (iterator != parent->children.end()) {
      parent->children.erase(iterator);
    }
    impl_->parent = nullptr;
  }
  // Children may outlive this node (a Widget or test can keep one alive).
  // Clear their parent first; Taitank's destructor clears the raw Taitank
  // parent on its own, but Impl::parent is ours to maintain.
  for (Impl* child : impl_->children) {
    child->parent = nullptr;
  }
  impl_->children.clear();
  if (impl_->node != nullptr) {
    taitank::NodeFree(impl_->node);
    impl_->node = nullptr;
  }
}

void LayoutNode::SetWidth(float width) {
  taitank::SetWidth(impl_->node, width);
}

void LayoutNode::SetHeight(float height) {
  taitank::SetHeight(impl_->node, height);
}

void LayoutNode::SetMinWidth(float width) {
  taitank::SetMinWidth(impl_->node, width);
}

void LayoutNode::SetMaxWidth(float width) {
  taitank::SetMaxWidth(impl_->node, width);
}

void LayoutNode::SetMinHeight(float height) {
  taitank::SetMinHeight(impl_->node, height);
}

void LayoutNode::SetMaxHeight(float height) {
  taitank::SetMaxHeight(impl_->node, height);
}

void LayoutNode::SetFlexGrow(float grow) {
  taitank::SetFlexGrow(impl_->node, grow);
}

void LayoutNode::SetFlexShrink(float shrink) {
  taitank::SetFlexShrink(impl_->node, shrink);
}

void LayoutNode::SetFlexBasis(float basis) {
  taitank::SetFlexBasis(impl_->node, basis);
}

void LayoutNode::SetFlexDirection(FlexDirection direction) {
  taitank::SetFlexDirection(impl_->node, ToTaitankDirection(direction));
}

void LayoutNode::SetFlexWrap(FlexWrap wrap) {
  taitank::SetFlexWrap(impl_->node, ToTaitankWrap(wrap));
}

void LayoutNode::SetJustifyContent(JustifyContent justify) {
  taitank::SetJustifyContent(impl_->node, ToTaitankJustify(justify));
}

void LayoutNode::SetAlignItems(AlignItems align) {
  taitank::SetAlignItems(impl_->node, ToTaitankAlign(align));
}

void LayoutNode::SetAlignSelf(AlignItems align) {
  taitank::SetAlignSelf(impl_->node, ToTaitankAlign(align));
}

void LayoutNode::ResetAlignSelf() {
  taitank::SetAlignSelf(impl_->node, taitank::FLEX_ALIGN_AUTO);
}

void LayoutNode::SetVisible(bool visible) {
  taitank::SetDisplay(impl_->node,
                      visible ? taitank::DISPLAY_TYPE_FLEX : taitank::DISPLAY_TYPE_NONE);
}

void LayoutNode::SetPadding(float padding) {
  taitank::SetPadding(impl_->node, taitank::CSS_ALL, padding);
}

void LayoutNode::SetMargin(float margin) {
  taitank::SetMargin(impl_->node, taitank::CSS_ALL, margin);
}

void LayoutNode::SetTextNode() {
  taitank::SetNodeType(impl_->node, taitank::NODETYPE_TEXT);
}

void LayoutNode::SetMeasureFunction(MeasureFunction measure) {
  // Taitank refuses the call when this node already has children. Only record
  // the callback and the measure flag when Taitank accepted it, so the
  // InsertChild leaf check stays in sync with Taitank's own measure state.
  if (taitank::SetMeasureFunction(impl_->node, &Impl::MeasureTrampoline)) {
    impl_->measure = std::move(measure);
    impl_->measure_enabled = true;
  }
}

auto LayoutNode::InsertChild(const std::shared_ptr<LayoutNode>& child, std::uint32_t index)
    -> bool {
  if (child == nullptr || child->impl_ == nullptr || child.get() == this) {
    return false;
  }
  // A measured node is a leaf; Taitank refuses children on it.
  if (impl_->measure_enabled) {
    return false;
  }
  // Reject duplicate insertion instead of corrupting the child vectors.
  if (child->impl_->parent == impl_.get()) {
    return false;
  }
  // Index is an insertion position in [0, ChildCount()].
  if (static_cast<std::size_t>(index) > impl_->children.size()) {
    return false;
  }
  // Inserting an ancestor under this node would close a cycle. Walk up from
  // this node and reject when the candidate already contains us.
  for (Impl* ancestor = impl_->parent; ancestor != nullptr; ancestor = ancestor->parent) {
    if (ancestor == child->impl_.get()) {
      return false;
    }
  }

  // Everything is validated. Reparent atomically: remember the old position
  // so a rejected Taitank insert can be rolled back.
  Impl* old_parent = child->impl_->parent;
  std::size_t old_index = 0;
  if (old_parent != nullptr) {
    const auto iterator = std::ranges::find(old_parent->children, child->impl_.get());
    old_index = static_cast<std::size_t>(iterator - old_parent->children.begin());
    (void)taitank::RemoveChild(old_parent->node, child->impl_->node);
    if (iterator != old_parent->children.end()) {
      old_parent->children.erase(iterator);
    }
    child->impl_->parent = nullptr;
  }

  if (!taitank::InsertChild(impl_->node, child->impl_->node, index)) {
    // Taitank rejects a null node or a measure parent; both are checked
    // above, but restore the old parent if it ever refuses for another reason.
    if (old_parent != nullptr && taitank::InsertChild(old_parent->node, child->impl_->node,
                                                      static_cast<std::uint32_t>(old_index))) {
      old_parent->children.insert(
          old_parent->children.begin() + static_cast<std::ptrdiff_t>(old_index),
          child->impl_.get());
      child->impl_->parent = old_parent;
    }
    return false;
  }

  impl_->children.insert(impl_->children.begin() + static_cast<std::ptrdiff_t>(index),
                         child->impl_.get());
  child->impl_->parent = impl_.get();
  return true;
}

void LayoutNode::RemoveChild(const std::shared_ptr<LayoutNode>& child) {
  if (child == nullptr || child->impl_ == nullptr) {
    return;
  }
  // Only touch the child when it is actually ours; a stale call must not
  // detach it from a newer parent.
  if (child->impl_->parent != impl_.get()) {
    return;
  }
  (void)taitank::RemoveChild(impl_->node, child->impl_->node);
  const auto iterator = std::ranges::find(impl_->children, child->impl_.get());
  if (iterator != impl_->children.end()) {
    impl_->children.erase(iterator);
  }
  child->impl_->parent = nullptr;
}

void LayoutNode::MarkDirty() {
  taitank::MarkDirty(impl_->node);
}

auto LayoutNode::Parent() const noexcept -> LayoutNode* {
  return impl_->parent == nullptr ? nullptr : impl_->parent->owner;
}

auto LayoutNode::ChildCount() const noexcept -> std::size_t {
  return impl_->children.size();
}

void LayoutNode::Layout(float width, float height) {
  taitank::DoLayout(impl_->node, width, height);
}

auto LayoutNode::Left() const noexcept -> float {
  return taitank::GetLeft(impl_->node);
}

auto LayoutNode::Top() const noexcept -> float {
  return taitank::GetTop(impl_->node);
}

auto LayoutNode::Width() const noexcept -> float {
  return taitank::GetWidth(impl_->node);
}

auto LayoutNode::Height() const noexcept -> float {
  return taitank::GetHeight(impl_->node);
}

}  // namespace lume
