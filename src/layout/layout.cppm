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

  void Layout(float width, float height);

  [[nodiscard]] auto Left() const noexcept -> float;
  [[nodiscard]] auto Top() const noexcept -> float;
  [[nodiscard]] auto Width() const noexcept -> float;
  [[nodiscard]] auto Height() const noexcept -> float;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace lume
