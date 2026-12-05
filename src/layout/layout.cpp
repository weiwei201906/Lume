module;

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
  Impl* parent = nullptr;
  MeasureFunction measure;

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
  impl_->node = taitank::NodeCreate();
  // LayoutNode is non-movable, so the context pointer remains valid.
  taitank::SetContext(impl_->node, impl_.get());
}

LayoutNode::~LayoutNode() {
  if (impl_ != nullptr && impl_->node != nullptr) {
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
  impl_->measure = std::move(measure);
  taitank::SetMeasureFunction(impl_->node, &Impl::MeasureTrampoline);
}

void LayoutNode::InsertChild(const std::shared_ptr<LayoutNode>& child, std::uint32_t index) {
  if (child == nullptr || child.get() == this) {
    return;
  }
  if (child->impl_->parent != nullptr) {
    (void)taitank::RemoveChild(child->impl_->parent->node, child->impl_->node);
  }
  child->impl_->parent = impl_.get();
  taitank::InsertChild(impl_->node, child->impl_->node, index);
}

void LayoutNode::RemoveChild(const std::shared_ptr<LayoutNode>& child) {
  if (child != nullptr) {
    (void)taitank::RemoveChild(impl_->node, child->impl_->node);
    if (child->impl_->parent == impl_.get()) {
      child->impl_->parent = nullptr;
    }
  }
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
