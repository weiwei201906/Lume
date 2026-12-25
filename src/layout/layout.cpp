module;

#include <algorithm>
#include <cmath>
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
  LayoutNode::LayoutStats stats;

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

namespace {

// Lume's Taitank node. TaitankNode::Layout() ends with ConvertLayoutResult(),
// which walks every node in the tree and rounds its layout result to the pixel
// grid even when nothing below it changed. That single trailing pass is what
// keeps a leaf-dirty layout O(total nodes). Taitank's public members and
// protected LayoutImpl/ConvertLayoutResult hooks let a derived node run the
// same incremental LayoutImpl (with Taitank's own cache short-circuiting clean
// siblings) followed by a selective conversion that only visits subtrees the
// pass touched. All Taitank entry points accept the base pointer, and
// NodeFree() deletes through TaitankNode's virtual destructor.
class LumeTaitankNode final : public taitank::TaitankNode {
 public:
  LumeTaitankNode() = default;

  // Mirrors TaitankNode::Layout() (constraint bootstrap, LayoutImpl, root
  // position, pixel conversion) with the selective conversion pass.
  void LayoutIncremental(float parent_width, float parent_height,
                         LayoutNode::LayoutStats* stats) {
    if (isUndefined(style_.flex_basis_) &&
        !isUndefined(style_.dim_[taitank::kAxisDim[style_.flex_direction_]])) {
      style_.flex_basis_ = style_.dim_[taitank::kAxisDim[style_.flex_direction_]];
    }

    bool style_width_reset = false;
    if (isUndefined(style_.dim_[taitank::DIMENSION_WIDTH]) && isDefined(parent_width)) {
      const float container_width = parent_width - GetMargin(taitank::FLEX_DIRECTION_ROW);
      style_.SetDimension(taitank::DIMENSION_WIDTH,
                          container_width > 0.0F ? container_width : 0.0F);
      style_width_reset = true;
    }

    bool style_height_reset = false;
    if (isUndefined(style_.dim_[taitank::DIMENSION_HEIGHT]) && isDefined(parent_height)) {
      const float container_height = parent_height - GetMargin(taitank::FLEX_DIRECTION_COLUMN);
      style_.SetDimension(taitank::DIMENSION_HEIGHT,
                          container_height > 0.0F ? container_height : 0.0F);
      style_height_reset = true;
    }

    LayoutImpl(parent_width, parent_height, taitank::DIRECTION_LTR, taitank::LAYOUT_ACTION_LAYOUT,
               nullptr);

    if (style_width_reset) {
      style_.SetDimension(taitank::DIMENSION_WIDTH, VALUE_UNDEFINED);
    }
    if (style_height_reset) {
      style_.SetDimension(taitank::DIMENSION_HEIGHT, VALUE_UNDEFINED);
    }

    const taitank::FlexDirection main_axis = ResolveMainAxis();
    const taitank::FlexDirection cross_axis = ResolveCrossAxis();
    SetLayoutStartPosition(main_axis, GetStartMargin(main_axis), true);
    SetLayoutEndPosition(main_axis, GetEndMargin(main_axis), true);
    SetLayoutStartPosition(cross_axis, GetStartMargin(cross_axis), true);
    SetLayoutEndPosition(cross_axis, GetEndMargin(cross_axis), true);

    // Taitank's default config uses scale factor 1.0; Lume never changes it.
    ConvertIncremental(0.0F, 0.0F, GetConfig()->GetScaleFactor(), stats);
  }

 private:
  // Last pixel-grid conversion applied to this node. Taitank keeps the raw
  // pre-conversion values in layout_result_ only until conversion overwrites
  // them; storing the converted result lets the next pass tell an untouched
  // clean node from a reflowed one.
  struct Converted {
    float left = 0.0F;
    float top = 0.0F;
    float width = 0.0F;
    float height = 0.0F;
    float abs_left = 0.0F;
    float abs_top = 0.0F;
    bool valid = false;
  };

  static auto SameRoundingOrigin(float lhs, float rhs) -> bool {
    // Taitank rounds absolute pixel edges. Moving an origin by a whole number
    // of pixels leaves every rounded edge unchanged, so a clean subtree that
    // only shifted by an integral amount keeps its previous conversion.
    const float delta = lhs - rhs;
    return std::fabs(delta - std::round(delta)) < 1.0e-3F;
  }

  // Equivalent to TaitankNode::ConvertLayoutResult(), but visits children only
  // when this node was recomputed, its converted geometry changed, or its
  // pixel origin moved. Everything else keeps its previously converted values.
  void ConvertIncremental(float abs_left, float abs_top, float scale,
                          LayoutNode::LayoutStats* stats) {
    ++stats->converted;
    const bool recomputed = has_new_layout_;
    has_new_layout_ = false;
    if (recomputed) {
      ++stats->recomputed;
    }

    const float left = layout_result_.position[taitank::CSS_LEFT];
    const float top = layout_result_.position[taitank::CSS_TOP];
    const float width = layout_result_.dim[taitank::DIMENSION_WIDTH];
    const float height = layout_result_.dim[taitank::DIMENSION_HEIGHT];

    const float raw_abs_left = abs_left + left;
    const float raw_abs_top = abs_top + top;
    const bool is_text = style_.node_type_ == taitank::NODETYPE_TEXT;

    const float rounded_left =
        taitank::RoundValueToPixelGrid(left, scale, false, is_text);
    const float rounded_top =
        taitank::RoundValueToPixelGrid(top, scale, false, is_text);
    const bool fractional_width = !taitank::FloatIsEqual(fmodf(width * scale, 1.0), 0.0) &&
                                  !taitank::FloatIsEqual(fmodf(width * scale, 1.0), 1.0);
    const bool fractional_height = !taitank::FloatIsEqual(fmodf(height * scale, 1.0), 0.0) &&
                                   !taitank::FloatIsEqual(fmodf(height * scale, 1.0), 1.0);
    const float abs_right = raw_abs_left + width;
    const float abs_bottom = raw_abs_top + height;
    const float rounded_width =
        taitank::RoundValueToPixelGrid(abs_right, scale, (is_text && fractional_width),
                                       (is_text && !fractional_width)) -
        taitank::RoundValueToPixelGrid(raw_abs_left, scale, false, is_text);
    const float rounded_height =
        taitank::RoundValueToPixelGrid(abs_bottom, scale, (is_text && fractional_height),
                                       (is_text && !fractional_height)) -
        taitank::RoundValueToPixelGrid(raw_abs_top, scale, false, is_text);

    const bool was_valid = converted_.valid;
    const bool geometry_changed =
        !was_valid || converted_.left != rounded_left || converted_.top != rounded_top ||
        converted_.width != rounded_width || converted_.height != rounded_height;
    const bool origin_moved =
        was_valid && (!SameRoundingOrigin(raw_abs_left, converted_.abs_left) ||
                      !SameRoundingOrigin(raw_abs_top, converted_.abs_top));

    layout_result_.position[taitank::CSS_LEFT] = rounded_left;
    layout_result_.position[taitank::CSS_TOP] = rounded_top;
    layout_result_.dim[taitank::DIMENSION_WIDTH] = rounded_width;
    layout_result_.dim[taitank::DIMENSION_HEIGHT] = rounded_height;
    converted_.left = rounded_left;
    converted_.top = rounded_top;
    converted_.width = rounded_width;
    converted_.height = rounded_height;
    converted_.abs_left = raw_abs_left;
    converted_.abs_top = raw_abs_top;
    converted_.valid = true;

    // A recomputed node had its children's raw positions/dimensions rewritten
    // by Taitank's alignment pass, so they must be converted even when this
    // node's own rounded geometry happens to be unchanged. A clean, unmoved
    // subtree was not touched at all and is skipped as one unit.
    if (!recomputed && !geometry_changed && !origin_moved) {
      ++stats->skipped_subtrees;
      return;
    }
    for (taitank::TaitankNodeRef child : children_) {
      static_cast<LumeTaitankNode*>(child)->ConvertIncremental(raw_abs_left, raw_abs_top, scale,
                                                               stats);
    }
  }

  Converted converted_;
};

}  // namespace

LayoutNode::LayoutNode() : impl_(std::make_unique<Impl>()) {
  impl_->owner = this;
  impl_->node = new LumeTaitankNode();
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

void LayoutNode::SetOverflow(Overflow overflow) {
  taitank::SetOverflow(impl_->node, overflow == Overflow::kScroll ? taitank::OVERFLOW_SCROLL
                                                                  : taitank::OVERFLOW_VISIBLE);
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
  impl_->stats = {};
  static_cast<LumeTaitankNode*>(impl_->node)->LayoutIncremental(width, height, &impl_->stats);
}

auto LayoutNode::LastLayoutStats() const noexcept -> const LayoutStats& {
  return impl_->stats;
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
