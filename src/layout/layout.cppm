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
  void SetVisible(bool visible);
  void SetPadding(float padding);
  void SetMargin(float margin);
  void SetTextNode();

  using MeasureFunction = std::function<Size(float max_width, float max_height)>;
  void SetMeasureFunction(MeasureFunction measure);

  void InsertChild(const std::shared_ptr<LayoutNode>& child, std::uint32_t index);
  void RemoveChild(const std::shared_ptr<LayoutNode>& child);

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
