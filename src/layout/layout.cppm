// Taitank layout wrapper. Taitank headers stay in the implementation unit so
// the public module exposes only Lume vocabulary and smart-pointer ownership.
export module lume.layout;

import std;
import lume.core;

export namespace lume {

enum class FlexDirection : std::uint8_t {
  kRow,
  kColumn,
  kRowReverse,
  kColumnReverse,
};

enum class JustifyContent : std::uint8_t {
  kStart,
  kCenter,
  kEnd,
  kSpaceBetween,
  kSpaceAround,
};

enum class AlignItems : std::uint8_t {
  kStart,
  kCenter,
  kEnd,
  kStretch,
};

enum class FlexWrap : std::uint8_t {
  kNoWrap,
  kWrap,
  kWrapReverse,
};

// Content overflow behaviour for a layout node. kScroll marks a scroll
// container: Taitank measures its children without a main-axis height bound
// (the child's natural height is preserved instead of being shrunk to the
// viewport) while the container itself keeps its definite viewport height.
enum class Overflow : std::uint8_t {
  kVisible,
  kScroll,
};

// Owns one Taitank node. Widgets own a LayoutNode through shared_ptr and the
// layout tree inserts raw Taitank pointers; the owning widget tree keeps them
// alive.
class LayoutNode {
 public:
  LayoutNode();
  ~LayoutNode();

  LayoutNode(const LayoutNode&) = delete;
  LayoutNode& operator=(const LayoutNode&) = delete;
  LayoutNode(LayoutNode&&) = delete;
  LayoutNode& operator=(LayoutNode&&) = delete;

  void SetWidth(float width);
  void SetHeight(float height);
  void SetMinWidth(float width);
  void SetMaxWidth(float width);
  void SetMinHeight(float height);
  void SetMaxHeight(float height);
  void SetFlexGrow(float grow);
  void SetFlexShrink(float shrink);
  void SetFlexBasis(float basis);
  void SetFlexDirection(FlexDirection direction);
  void SetFlexWrap(FlexWrap wrap);
  void SetJustifyContent(JustifyContent justify);
  void SetAlignItems(AlignItems align);
  void SetAlignSelf(AlignItems align);
  // Restores Taitank's default "auto" align-self (inherits the parent's
  // AlignItems). Used by widget reconciliation when a rebuilt widget no longer
  // sets AlignSelf; Lume's AlignItems has no kAuto value of its own.
  void ResetAlignSelf();
  void SetVisible(bool visible);
  void SetPadding(float padding);
  void SetMargin(float margin);
  void SetTextNode();
  void SetOverflow(Overflow overflow);

  using MeasureFunction = std::function<Size(float max_width, float max_height)>;
  // Taitank only accepts a measure function on a leaf node; calling this on a
  // node that already has children leaves the node unmeasured. A measured node
  // cannot take children afterwards.
  void SetMeasureFunction(MeasureFunction measure);

  // Inserts child at index in [0, ChildCount()]. A child that already belongs
  // to another node is reparented first. Returns false without changing
  // anything when child is null/self/duplicate, index is out of range, the
  // insertion would create an ancestor cycle, or this node has a measure
  // function (Text and other measured nodes are leaves).
  auto InsertChild(const std::shared_ptr<LayoutNode>& child, std::uint32_t index) -> bool;
  void RemoveChild(const std::shared_ptr<LayoutNode>& child);

  // Marks the Taitank node and its ancestors dirty and clears their layout
  // caches. Widgets call this for changes that do not go through a Taitank
  // style setter, such as text content and font size.
  void MarkDirty();

  [[nodiscard]] auto Parent() const noexcept -> LayoutNode*;
  [[nodiscard]] auto ChildCount() const noexcept -> std::size_t;

  // Lays out this node as a layout root with the given constraints.
  //
  // Taitank caches measure/layout results per node and clears a node's cache
  // only when that node (or a descendant) is dirtied, so LayoutImpl recomputes
  // just the dirty spine and returns cached sizes for clean siblings. Taitank's
  // own DoLayout then ends in an unconditional full-tree
  // ConvertLayoutResult() pass, which is O(total nodes) even when one leaf
  // changed. Lume performs the same pixel-grid conversion selectively: a node
  // is converted only when it was recomputed, when its converted geometry
  // changed, or when its pixel origin moved; an untouched, unmoved clean
  // subtree keeps its previous conversion and is skipped as one unit.
  // LastLayoutStats() reports the resulting counters.
  //
  // Root resizes naturally recompute every node whose constraints changed;
  // dirty ancestors are always re-run by Taitank because their children's
  // sizes may have changed.
  void Layout(float width, float height);

  [[nodiscard]] auto Left() const noexcept -> float;
  [[nodiscard]] auto Top() const noexcept -> float;
  [[nodiscard]] auto Width() const noexcept -> float;
  [[nodiscard]] auto Height() const noexcept -> float;

  // Work counters for the most recent Layout() call on this node.
  struct LayoutStats {
    // Taitank nodes that actually recomputed layout (cache miss).
    std::size_t recomputed = 0;
    // Nodes whose rounded layout result was visited/refreshed by the
    // incremental conversion pass.
    std::size_t converted = 0;
    // Clean subtrees skipped by the conversion pass because neither the
    // subtree nor any of its ancestors changed.
    std::size_t skipped_subtrees = 0;
  };

  [[nodiscard]] auto LastLayoutStats() const noexcept -> const LayoutStats&;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace lume
