// Widget base class and the application-level widget registry.
//
// Ownership: a parent owns its children with shared_ptr. A child points back
// with weak_ptr, so the tree has no ownership cycles. Each widget owns one
// LayoutNode; Taitank stores raw parent/child links, which are valid for as
// long as the widget tree is alive.
//
// Concrete widgets live in their own modules and are re-exported
// by lume.widget.defaults.
export module lume.widget;

import std;
import lume.core;
import lume.layout;
import lume.render;

export namespace lume {

// Monotonic paint generation for the widget tree.
//
// Every mutation that can change painted output bumps the value. The
// application compares the current value with the one it last submitted and
// skips painting when neither input, animations, coroutines, nor the generation
// changed. The type is a plain counter so it can be unit-tested on its own.
// Each WidgetTree owns one; the compatibility instance returned by
// GlobalSceneGeneration() is thread-local to the UI thread.
class SceneGeneration {
 public:
  void MarkDirty() noexcept {
    ++generation_;
  }

  [[nodiscard]] auto Value() const noexcept -> std::uint64_t {
    return generation_;
  }

 private:
  std::uint64_t generation_ = 0;
};

// Compatibility paint epoch for the current UI thread. Widget trees bump this
// epoch alongside their own per-tree WidgetTree::Generation(), so the
// application frame loop and legacy callers still observe every paint change.
// It is thread-local: two threads (and their trees) never share it. New code
// that needs per-tree paint tracking should use WidgetTree::Generation().
[[nodiscard]] auto GlobalSceneGeneration() -> SceneGeneration&;

// Marks the compatibility paint epoch dirty. Equivalent to
// GlobalSceneGeneration().MarkDirty(). Mounted widgets call their tree, which
// bumps both the tree generation and this epoch.
void MarkPaintDirty() noexcept;

class WidgetTree;
class BuildableWidget;
class StatefulWidget;
class StateBase;

// Optional sibling identity for declarative child reconciliation.
//
// Lume widgets are the retained elements: a mounted widget keeps its object
// identity across parent rebuilds. Without help, a parent that builds fresh
// child objects would have to replace them, losing child State, TextField
// text/cursor, focus, and animations. ReconcileChildren (and BuildableWidget's
// build pass, which uses it) reuses a retained child when the new widget has
// the same runtime type and the same key. Unkeyed children are matched by
// position and runtime type.
//
// Keys are compared by value and only need to be unique among the children of
// one parent. An unset (default-constructed) key means "unkeyed". Integer and
// string keys live in separate domains, so Key::FromIndex(3) does not equal
// Key("3").
//
//   Counter::Build(Options().WithKey(Key("row-3")))
//   Counter::Build(Options().WithKey(Key::FromIndex(index)))
//
// SetKey changes the identity used by the next reconciliation; it does not
// dirty layout or paint by itself. Duplicate keys among siblings are rejected
// with std::invalid_argument before the tree is modified.
class Key {
 public:
  Key() = default;

  explicit Key(std::string value) : value_(std::move(value)) {}

  explicit Key(std::int64_t value) : value_(value) {}

  // Builds an integer key from a list index without a narrowing warning.
  [[nodiscard]] static auto FromIndex(std::size_t index) -> Key {
    return Key{static_cast<std::int64_t>(index)};
  }

  [[nodiscard]] auto IsSet() const noexcept -> bool {
    return value_.index() != 0;
  }

  [[nodiscard]] auto Hash() const noexcept -> std::size_t;
  [[nodiscard]] auto ToString() const -> std::string;

  friend auto operator==(const Key& left, const Key& right) noexcept -> bool {
    return left.value_ == right.value_;
  }

  friend auto operator<=>(const Key& left, const Key& right) noexcept -> std::strong_ordering {
    return left.value_ <=> right.value_;
  }

 private:
  std::variant<std::monostate, std::int64_t, std::string> value_;
};

class Widget : public std::enable_shared_from_this<Widget> {
 public:
  // Configuration value for declaring a widget tree without a constructor
  // call per node. Unset fields leave the concrete widget's defaults intact.
  // Base fields are applied by Apply(); the static Build() factories in the
  // concrete widget modules apply widget-specific fields and attach children.
  struct Options {
    // Sibling identity used when a parent reconciles its children. Unset keeps
    // the child unkeyed (matched by position and runtime type).
    std::optional<Key> key;
    std::optional<float> width;
    std::optional<float> height;
    std::optional<float> min_width;
    std::optional<float> max_width;
    std::optional<float> min_height;
    std::optional<float> max_height;
    std::optional<float> flex_grow;
    std::optional<float> flex_shrink;
    std::optional<float> flex_basis;
    std::optional<float> padding;
    std::optional<float> margin;
    std::optional<FlexDirection> flex_direction;
    std::optional<FlexWrap> flex_wrap;
    std::optional<JustifyContent> justify_content;
    std::optional<AlignItems> align_items;
    std::optional<AlignItems> align_self;
    std::optional<bool> visible;
    std::optional<bool> focusable;
    std::optional<bool> clip_to_bounds;
    std::optional<Color> background;
    std::optional<float> opacity;
    std::optional<std::function<void()>> on_click;

    // Widget-specific options. A factory ignores fields its widget does not
    // have; see docs/widgets.md for the applicability table.
    std::optional<std::string> text;
    std::optional<std::string> label;
    std::optional<std::string> placeholder;
    std::optional<std::string> font_path;
    std::optional<float> font_size;
    std::optional<Color> text_color;
    std::optional<float> corner_radius;
    std::optional<std::function<void(std::string_view)>> on_changed;
    std::optional<std::function<void(std::string_view)>> on_submit;

    std::vector<std::shared_ptr<Widget>> children;

    auto WithKey(Key value) const -> Options {
      auto next = *this;
      next.key = std::move(value);
      return next;
    }

    // Convenience overloads so WithKey("row-3") and WithKey(index) work
    // without spelling an explicit Key.
    auto WithKey(std::string_view value) const -> Options {
      return WithKey(Key{std::string{value}});
    }

    auto WithKey(std::int64_t value) const -> Options {
      return WithKey(Key{value});
    }

    auto WithWidth(float value) const -> Options {
      auto next = *this;
      next.width = value;
      return next;
    }

    auto WithHeight(float value) const -> Options {
      auto next = *this;
      next.height = value;
      return next;
    }

    auto WithMinWidth(float value) const -> Options {
      auto next = *this;
      next.min_width = value;
      return next;
    }

    auto WithMaxWidth(float value) const -> Options {
      auto next = *this;
      next.max_width = value;
      return next;
    }

    auto WithMinHeight(float value) const -> Options {
      auto next = *this;
      next.min_height = value;
      return next;
    }

    auto WithMaxHeight(float value) const -> Options {
      auto next = *this;
      next.max_height = value;
      return next;
    }

    auto WithFlexGrow(float value) const -> Options {
      auto next = *this;
      next.flex_grow = value;
      return next;
    }

    auto WithFlexShrink(float value) const -> Options {
      auto next = *this;
      next.flex_shrink = value;
      return next;
    }

    auto WithFlexBasis(float value) const -> Options {
      auto next = *this;
      next.flex_basis = value;
      return next;
    }

    auto WithPadding(float value) const -> Options {
      auto next = *this;
      next.padding = value;
      return next;
    }

    auto WithMargin(float value) const -> Options {
      auto next = *this;
      next.margin = value;
      return next;
    }

    auto WithFlexDirection(FlexDirection value) const -> Options {
      auto next = *this;
      next.flex_direction = value;
      return next;
    }

    auto WithFlexWrap(FlexWrap value) const -> Options {
      auto next = *this;
      next.flex_wrap = value;
      return next;
    }

    auto WithJustifyContent(JustifyContent value) const -> Options {
      auto next = *this;
      next.justify_content = value;
      return next;
    }

    auto WithAlignItems(AlignItems value) const -> Options {
      auto next = *this;
      next.align_items = value;
      return next;
    }

    auto WithAlignSelf(AlignItems value) const -> Options {
      auto next = *this;
      next.align_self = value;
      return next;
    }

    auto WithVisible(bool value) const -> Options {
      auto next = *this;
      next.visible = value;
      return next;
    }

    auto WithFocusable(bool value) const -> Options {
      auto next = *this;
      next.focusable = value;
      return next;
    }

    auto WithClipToBounds(bool value) const -> Options {
      auto next = *this;
      next.clip_to_bounds = value;
      return next;
    }

    auto WithBackground(const Color& value) const -> Options {
      auto next = *this;
      next.background = value;
      return next;
    }

    auto WithOpacity(float value) const -> Options {
      auto next = *this;
      next.opacity = value;
      return next;
    }

    auto WithOnClick(std::function<void()> value) const -> Options {
      auto next = *this;
      next.on_click = std::move(value);
      return next;
    }

    auto WithText(std::string value) const -> Options {
      auto next = *this;
      next.text = std::move(value);
      return next;
    }

    auto WithLabel(std::string value) const -> Options {
      auto next = *this;
      next.label = std::move(value);
      return next;
    }

    auto WithPlaceholder(std::string value) const -> Options {
      auto next = *this;
      next.placeholder = std::move(value);
      return next;
    }

    auto WithFontPath(std::string value) const -> Options {
      auto next = *this;
      next.font_path = std::move(value);
      return next;
    }

    auto WithFontSize(float value) const -> Options {
      auto next = *this;
      next.font_size = value;
      return next;
    }

    auto WithTextColor(const Color& value) const -> Options {
      auto next = *this;
      next.text_color = value;
      return next;
    }

    auto WithCornerRadius(float value) const -> Options {
      auto next = *this;
      next.corner_radius = value;
      return next;
    }

    auto WithOnChanged(std::function<void(std::string_view)> value) const -> Options {
      auto next = *this;
      next.on_changed = std::move(value);
      return next;
    }

    auto WithOnSubmit(std::function<void(std::string_view)> value) const -> Options {
      auto next = *this;
      next.on_submit = std::move(value);
      return next;
    }

    auto WithChildren(std::vector<std::shared_ptr<Widget>> value) const -> Options {
      auto next = *this;
      next.children = std::move(value);
      return next;
    }

    // Builds a plain Widget with the base options applied and the configured
    // children attached.
    [[nodiscard]] auto Build() const -> std::shared_ptr<Widget>;
  };

  Widget();
  virtual ~Widget();

  Widget(const Widget&) = delete;
  Widget& operator=(const Widget&) = delete;

  auto AddChild(std::shared_ptr<Widget> child) -> Widget&;
  auto RemoveChild(const std::shared_ptr<Widget>& child) -> Widget&;

  // Registers this widget and its descendants with tree and repairs weak
  // parent links for subtrees assembled inside constructors (where
  // weak_from_this() was empty during AddChild). WidgetTree::Mount calls this
  // on the root. Passing nullptr detaches the subtree from its tree; parent
  // links are kept.
  void AdoptTree(WidgetTree* tree = nullptr);

  // Owning tree while mounted, or nullptr for an unmounted tree.
  [[nodiscard]] auto Tree() const noexcept -> WidgetTree* {
    return tree_;
  }

  [[nodiscard]] auto Children() const noexcept -> const std::vector<std::shared_ptr<Widget>>& {
    return children_;
  }

  [[nodiscard]] auto Parent() const noexcept -> std::shared_ptr<Widget> {
    return parent_.lock();
  }

  // Non-owning back-pointer for hot traversal paths. It is set on attach and
  // cleared on detach or parent destruction, so it stays valid for widgets
  // built inside a constructor where weak_from_this() is still empty.
  [[nodiscard]] auto ParentRaw() const noexcept -> Widget* {
    return parent_raw_;
  }

  auto SetBackground(const Color& color) -> Widget&;
  auto SetOpacity(float opacity) -> Widget&;
  auto SetWidth(float width) -> Widget&;
  auto SetHeight(float height) -> Widget&;
  auto SetMinWidth(float width) -> Widget&;
  auto SetMaxWidth(float width) -> Widget&;
  auto SetMinHeight(float height) -> Widget&;
  auto SetMaxHeight(float height) -> Widget&;
  auto SetFlexGrow(float grow) -> Widget&;
  auto SetFlexShrink(float shrink) -> Widget&;
  auto SetFlexBasis(float basis) -> Widget&;
  auto SetPadding(float padding) -> Widget&;
  auto SetMargin(float margin) -> Widget&;
  auto SetFlexDirection(FlexDirection direction) -> Widget&;
  auto SetFlexWrap(FlexWrap wrap) -> Widget&;
  auto SetJustifyContent(JustifyContent justify) -> Widget&;
  auto SetAlignItems(AlignItems align) -> Widget&;
  auto SetAlignSelf(AlignItems align) -> Widget&;
  auto SetVisible(bool visible) -> Widget&;
  auto SetFocusable(bool focusable) -> Widget&;
  // Enables or disables rectangular clipping to Bounds() for this widget's
  // own paint and its descendants. When enabled, PaintTree wraps the subtree
  // in Save / ClipRect(Bounds()) / Restore commands, so overflowing children
  // and painted content such as long Button labels cannot bleed outside this
  // widget. Nested clipped widgets intersect naturally in the backend's clip
  // stack. Clipping is opt-in (the default is false) to keep the command
  // stream and paint cost unchanged for trees that do not need it; Button
  // enables it by default because its centered label is painted rather than
  // measured by layout. Clipping affects paint only and never layout or hit
  // testing. Setting the same value is a no-op.
  auto SetClipToBounds(bool clip_to_bounds) -> Widget&;
  auto SetOnClick(std::function<void()> callback) -> Widget&;

  // Declarative sibling identity; see Key. Setting a key never marks layout or
  // paint dirty. Keys are read when the parent (or a BuildableWidget) next
  // reconciles its children; duplicate keys among siblings throw
  // std::invalid_argument before the tree is modified.
  auto SetKey(Key key) -> Widget&;
  auto SetKey(std::string_view key) -> Widget&;
  auto SetKey(std::int64_t key) -> Widget&;

  [[nodiscard]] auto GetKey() const noexcept -> const Key& {
    return key_;
  }

  // Applies every base option that is set. Widget-specific options and
  // children are ignored; factories handle those.
  auto Apply(const Options& options) -> Widget&;

  // Reconciles this widget's children against a declarative list. Every entry
  // must be either a fresh widget (no parent) or an existing child of this
  // widget; null, self, ancestor, duplicate, and foreign-parent entries are
  // ignored. A fresh entry reuses an existing child when its runtime type and
  // key match: the retained widget is kept (so its State, TextField text and
  // cursor, focus, and animations survive), its configuration is refreshed
  // through UpdateFrom(), and its children are reconciled in turn. Entries that
  // match nothing are mounted; old children that match no entry are unmounted.
  // Keyed children may move to any position; unkeyed children are matched by
  // position and runtime type. Duplicate keys among desired or existing
  // children throw std::invalid_argument before anything is changed.
  //
  // BuildableWidget uses this on every build; it is also available to plain
  // container widgets that want retained reconciliation outside Build().
  auto ReconcileChildren(std::vector<std::shared_ptr<Widget>> desired) -> Widget&;

  [[nodiscard]] auto HasOnClick() const noexcept -> bool {
    return static_cast<bool>(on_click_);
  }

  [[nodiscard]] auto ClipToBounds() const noexcept -> bool {
    return clip_to_bounds_;
  }

  void Layout(float width, float height);
  // Paints this widget and its visible descendants. Widgets with clipping
  // enabled bracket their paint and children with Save / ClipRect / Restore;
  // subtrees completely outside an ancestor's clip are skipped.
  void PaintTree(PaintContext& context) const;

  // Returns the topmost hit-testable widget at point, or nullptr. Widgets that
  // override HitTestSelf() to return false (for example a callback-less
  // Button) are transparent to hit testing: the search continues with their
  // children, then parents and earlier siblings.
  [[nodiscard]] auto HitTest(const Point& point) -> std::shared_ptr<Widget>;
  virtual auto OnPointerEvent(const PointerEvent& event) -> bool;
  virtual void OnPointerCancel();
  virtual auto OnKeyEvent(const KeyEvent& event) -> bool;

  // Requests focus for this widget in its owning tree (or in the thread-local
  // detached slot when the widget is not mounted). Refused for non-focusable
  // widgets.
  void RequestFocus();
  // Clears focus when this widget is the focused widget. Tree-aware: only the
  // owning tree is touched; an unmounted widget clears the detached slot.
  void ReleaseFocus();

  // Compatibility focus/click helpers for unmounted widgets and single-tree
  // callers. New code should use WidgetTree's focus and click-target methods;
  // mounted widgets are resolved through their owning tree.
  static void ClearFocus();
  [[nodiscard]] static auto Focused() -> std::shared_ptr<Widget>;
  [[nodiscard]] static auto IsFocused(const Widget* widget) noexcept -> bool;
  static void SetClickTarget(Widget* widget) noexcept;
  [[nodiscard]] static auto ClickTarget() noexcept -> Widget*;

  [[nodiscard]] auto Bounds() const noexcept -> const Rect& {
    return bounds_;
  }

  // Counters for the most recent Layout() call on this widget. `visited` is
  // the number of widgets whose bounds were recomputed; `skipped_subtrees` is
  // the number of clean child subtrees whose cached bounds were unchanged and
  // were therefore not walked. An unchanged-tree Layout() resets both to zero.
  struct LayoutStats {
    std::size_t visited = 0;
    std::size_t skipped_subtrees = 0;
  };

  [[nodiscard]] auto LastLayoutStats() const noexcept -> const LayoutStats& {
    return last_layout_stats_;
  }

 protected:
  [[nodiscard]] auto LayoutNodeRef() const noexcept -> const std::shared_ptr<LayoutNode>& {
    return layout_;
  }

  [[nodiscard]] auto Opacity() const noexcept -> float {
    return opacity_;
  }

  [[nodiscard]] auto Background() const noexcept -> const Color& {
    return background_;
  }

  void MarkNeedsLayout();

  // Advances the owning tree's paint generation (or the thread-local
  // compatibility epoch for an unmounted widget). Derived widgets call this
  // for paint-only changes; layout changes go through MarkNeedsLayout().
  void MarkPaintDirty() noexcept;

  // Copies the configuration of a freshly built same-type widget onto this
  // retained widget during reconciliation. Base Widget copies every base
  // option through the normal setters, so unchanged values stay clean. Derived
  // widgets with configuration fields override this, call
  // Widget::UpdateFrom(next), then copy their own fields. Implementations must
  // copy configuration only; children are reconciled by ReconcileChildren().
  virtual void UpdateFrom(const Widget& next);

  // Hit-test participation hook for a point already known to be inside
  // Bounds(). Returning false makes this widget itself transparent to hit
  // testing while leaving its children eligible. Button overrides it to report
  // false without an on_click callback, so a disabled/callback-less Button does
  // not capture the pointer or consume events meant for a clickable ancestor.
  [[nodiscard]] virtual auto HitTestSelf() const noexcept -> bool {
    return true;
  }

  virtual void Paint(PaintContext& context) const;

  // Mount/unmount hooks run on the UI thread when a subtree enters or leaves
  // a WidgetTree. BuildableWidget uses them to create/dispose State and to
  // build its child. They must be idempotent because mount can revisit a
  // freshly built child.
  virtual void OnMount();
  virtual void OnUnmount();
  // Runs one scheduled rebuild for this widget. Called by WidgetTree::Build.
  virtual void BuildDirty();
  [[nodiscard]] virtual auto IsBuildDirty() const noexcept -> bool;

 private:
  void UpdateBounds(float parent_left, float parent_top, bool force_full, LayoutStats* stats);
  void AdoptChildren();
  // Empties a freshly built (unmounted) shell widget: removes its layout
  // children and clears the back-pointers of the children moved out of it.
  void TakeShellChildren(Widget& shell, std::vector<std::shared_ptr<Widget>>* out);
  // PaintTree implementation carrying the clip rectangle inherited from the
  // nearest clipped ancestor (nullptr when no ancestor clips).
  void PaintTreeClipped(PaintContext& context, const Rect* inherited_clip) const;
  [[nodiscard]] auto HitTestRaw(const Point& point) -> Widget*;

  // Destruction order: parent_, children_, layout_. Children are destroyed
  // before this widget's Taitank node. parent_raw_ is the lock-free traversal
  // form of parent_ (the weak_ptr is only needed for the owning Parent() API)
  // and is cleared wherever parent_ is cleared.
  friend class WidgetTree;
  friend class BuildableWidget;
  friend class StatefulWidget;
  friend class StateBase;

  std::weak_ptr<Widget> parent_;
  Widget* parent_raw_ = nullptr;
  WidgetTree* tree_ = nullptr;
  std::vector<std::shared_ptr<Widget>> children_;
  Key key_;
  bool children_adopted_ = false;
  std::shared_ptr<LayoutNode> layout_;
  Color background_ = Color::Transparent();
  float opacity_ = 1.0F;
  Rect bounds_;
  // Last values applied to Taitank. The defaults mirror Taitank's own style
  // defaults: NaN means auto for dimensions, min/max dimensions, and flex
  // basis, while padding, margin, grow, and shrink start at zero. Comparing
  // against this cache keeps repeated setters from bumping the scene
  // generation or the layout dirty flag. align_self_ stays empty until set
  // because Taitank's default is FLEX_ALIGN_AUTO, which Lume does not expose.
  float style_width_ = std::numeric_limits<float>::quiet_NaN();
  float style_height_ = std::numeric_limits<float>::quiet_NaN();
  float style_min_width_ = std::numeric_limits<float>::quiet_NaN();
  float style_max_width_ = std::numeric_limits<float>::quiet_NaN();
  float style_min_height_ = std::numeric_limits<float>::quiet_NaN();
  float style_max_height_ = std::numeric_limits<float>::quiet_NaN();
  float style_flex_grow_ = 0.0F;
  float style_flex_shrink_ = 0.0F;
  float style_flex_basis_ = std::numeric_limits<float>::quiet_NaN();
  float style_padding_ = 0.0F;
  float style_margin_ = 0.0F;
  FlexDirection style_flex_direction_ = FlexDirection::kColumn;
  FlexWrap style_flex_wrap_ = FlexWrap::kNoWrap;
  JustifyContent style_justify_content_ = JustifyContent::kStart;
  AlignItems style_align_items_ = AlignItems::kStretch;
  std::optional<AlignItems> style_align_self_;
  float layout_width_ = -1.0F;
  float layout_height_ = -1.0F;
  bool layout_dirty_ = true;
  // False until the first layout computes Bounds(); the first pass is always a
  // full bounds refresh regardless of per-child dirty flags.
  bool bounds_valid_ = false;
  LayoutStats last_layout_stats_;
  // True while this widget is in its tree's pending-build queue. Owned by the
  // tree: set by MarkNeedsBuild, cleared when popped, detached, or discarded.
  bool build_queued_ = false;
  std::function<void()> on_click_;
  bool pressed_ = false;
  bool focusable_ = false;
  bool visible_ = true;
  bool clip_to_bounds_ = false;
};

// Input-routing state for one mounted widget tree. A tree owns focus, the
// click target chosen on pointer down, and the captured pointer target. It
// implements production pointer/key dispatch so applications and tests share
// one path:
//
//  - pointer down hit-tests the root, captures the hit target, selects the
//    nearest ancestor with a click callback, and bubbles the event;
//  - move/up dispatch to the captured target and bubble through a shared_ptr
//    ancestor chain pinned before any callback runs;
//  - key events go to the focused widget only.
//
// Widgets notify their tree when a subtree is detached, hidden, or destroyed;
// the tree then clears any focus, click-target, or capture state inside that
// subtree and cancels an in-flight gesture.
//
// Ownership and threading: a tree owns its paint generation, focus, click
// target, and pointer capture. It belongs to the thread that constructs it
// (the UI thread) for its whole lifetime. Public entry points called from any
// other thread are rejected and counted in ThreadViolations() instead of
// touching tree state. The process has no mutable global focus/click/tree
// registry: the legacy static Widget focus/click helpers only see trees on the
// calling thread, and the detached-widget fallback slots are thread-local.
class WidgetTree {
 public:
  WidgetTree();
  ~WidgetTree();

  WidgetTree(const WidgetTree&) = delete;
  WidgetTree& operator=(const WidgetTree&) = delete;

  // Mounts root as this tree's root, adopts the subtree (repairing Parent()
  // links for constructor-built trees), and clears focus/click/capture. Any
  // previous root is unmounted first.
  void Mount(std::shared_ptr<Widget> root);
  // Detaches the root, cancels an in-flight gesture, and clears focus, click
  // target, and capture. Widgets keep their structural parent links.
  void Unmount();

  [[nodiscard]] auto Root() const noexcept -> const std::shared_ptr<Widget>& {
    return root_;
  }

  [[nodiscard]] auto IsMounted() const noexcept -> bool {
    return root_ != nullptr;
  }

  // Monotonic paint generation for this tree alone. Every widget mutation that
  // can change painted output bumps it (and the thread-local compatibility
  // epoch read by GlobalSceneGeneration()). A change in another tree never
  // bumps this value.
  [[nodiscard]] auto Generation() const noexcept -> std::uint64_t;

  // Thread that created (and owns) this tree. UI-thread only.
  [[nodiscard]] auto OwnerThread() const noexcept -> std::thread::id {
    return owner_thread_;
  }

  [[nodiscard]] auto IsOwnerThread() const noexcept -> bool {
    return std::this_thread::get_id() == owner_thread_;
  }

  // Number of public tree calls made from a thread other than OwnerThread().
  // Such calls are rejected (no-op / false / nullptr) rather than mutating
  // state. Counts are cumulative for the tree's lifetime and are read atomically.
  [[nodiscard]] auto ThreadViolations() const noexcept -> std::size_t {
    return thread_violations_.load(std::memory_order_relaxed);
  }

  // Production dispatch. Returns true when a widget handled the event.
  auto DispatchPointer(const PointerEvent& event) -> bool;
  auto DispatchKey(const KeyEvent& event) -> bool;

  // Runs one scheduled rebuild pass for mounted widgets. Returns the number of
  // widgets built. SetState during a build defers to the next call; the pass is
  // bounded so a pathological Build loop cannot stall the UI thread.
  auto Build() -> std::size_t;

  // Schedules a mounted widget for rebuild on the next Build() call.
  void MarkNeedsBuild(Widget* widget);

  // Widgets waiting for the next Build() call.
  [[nodiscard]] auto PendingBuilds() const noexcept -> std::size_t;

  // Focus: at most one widget in the tree is focused. RequestFocus ignores
  // null, non-focusable, and foreign widgets.
  void RequestFocus(Widget* widget);
  void ClearFocus();
  [[nodiscard]] auto Focused() const noexcept -> std::shared_ptr<Widget>;
  [[nodiscard]] auto IsFocused(const Widget* widget) const noexcept -> bool;

  // Click target selected on pointer down.
  void SetClickTarget(Widget* widget) noexcept;
  [[nodiscard]] auto ClickTarget() const noexcept -> Widget*;

  // Captured pointer target, or nullptr when no gesture is in flight.
  [[nodiscard]] auto PointerCapture() const noexcept -> std::shared_ptr<Widget>;

 private:
  friend class Widget;
  friend class BuildableWidget;
  friend class StatefulWidget;
  friend class StateBase;

  void OnSubtreeDetached(Widget* subtree);
  void OnSubtreeDestroyed(Widget* subtree);
  void OnSubtreeHidden(Widget* subtree);
  void OnSubtreeAttached(Widget* subtree);
  void MountSubtree(Widget* widget);
  void UnmountSubtree(Widget* widget);
  void CancelPointer();
  void DiscardQueuedSubtree(Widget* subtree);
  // Returns false (and increments ThreadViolations()) when called off the
  // owning thread. Every public state-touching entry point checks this first.
  [[nodiscard]] auto CheckThread() const noexcept -> bool;
  // Bumps this tree's generation and the thread-local compatibility epoch.
  void MarkPaintDirty() noexcept;
  void ClearFocusInternal() noexcept;
  void UnmountInternal();

  // Pins a target and its ancestors with shared_ptr for the duration of a
  // dispatch. Shallow chains stay in an inline buffer so a captured drag does
  // not allocate; only chains deeper than kInlineCapacity spill into a vector.
  // Entries are ordered target first, root last.
  class PinnedChain {
   public:
    static constexpr std::size_t kInlineCapacity = 16;

    void Push(const std::shared_ptr<Widget>& widget);
    [[nodiscard]] auto View() const noexcept -> std::span<const std::shared_ptr<Widget>>;

   private:
    std::array<std::shared_ptr<Widget>, kInlineCapacity> inline_storage_{};
    std::vector<std::shared_ptr<Widget>> overflow_;
    std::size_t inline_size_ = 0;
  };

  [[nodiscard]] auto BuildChain(const std::shared_ptr<Widget>& target) const -> PinnedChain;

  std::shared_ptr<Widget> root_;
  // Per-tree paint generation; see Generation().
  SceneGeneration generation_;
  // Thread that owns this tree for its whole lifetime.
  std::thread::id owner_thread_;
  // Atomic so a wrong-thread call can be counted safely; only the owner thread
  // mutates the rest of the tree.
  mutable std::atomic<std::size_t> thread_violations_{0};
  // Liveness token shared with the compatibility registry entry, so a tree
  // destroyed on a foreign thread can never leave a dangling registry pointer.
  std::shared_ptr<int> alive_;
  std::weak_ptr<Widget> focused_;
  Widget* focused_raw_ = nullptr;
  Widget* click_target_ = nullptr;
  std::shared_ptr<Widget> capture_;
  // Widgets scheduled by SetState. WidgetTree owns only raw pointers; detach
  // and destruction remove entries before the widget goes away. Each widget
  // carries a build_queued_ marker so scheduling and duplicate checks are O(1).
  std::deque<Widget*> dirty_;
};

// Builds a mixed child list for Options::WithChildren and Build() factories.
template <typename... Widgets>
  requires(std::convertible_to<Widgets, std::shared_ptr<Widget>> && ...)
[[nodiscard]] auto Children(Widgets&&... widgets) -> std::vector<std::shared_ptr<Widget>> {
  std::vector<std::shared_ptr<Widget>> children;
  children.reserve(sizeof...(Widgets));
  (children.emplace_back(std::forward<Widgets>(widgets)), ...);
  return children;
}

// Base for widgets that build their children from State or configuration.
//
// A build may return one widget (BuildWidget(), the v0.1 single-child entry
// point) or a list (BuildWidgets(), used by multi-child builds). The result is
// reconciled against the children produced by the previous build: retained
// children are reused when their runtime type and Key match, so State,
// TextField text/cursor, focus, and animations survive ancestor rebuilds.
// BuildableWidget keeps the children produced by its own last build; a shell
// built by a parent is only its configuration and never overrides them.
//
// SetBuiltChild/SetBuiltChildren remain the imperative entry points; they use
// the same reconciliation, so setting the same node again keeps it mounted.
// Invalid output (null, self, ancestor, a widget owned by another parent) is
// ignored; duplicate sibling keys throw std::invalid_argument.
class BuildableWidget : public Widget {
 public:
  BuildableWidget() = default;
  ~BuildableWidget() override;

  auto SetBuiltChild(std::shared_ptr<Widget> child) -> BuildableWidget&;
  auto SetBuiltChildren(std::vector<std::shared_ptr<Widget>> children) -> BuildableWidget&;

  // First child produced by the most recent build, or nullptr when the build
  // produced none. For a multi-child build this is BuiltChildren().front().
  [[nodiscard]] auto BuiltChild() const noexcept -> const std::shared_ptr<Widget>& {
    return built_;
  }

  // Every child produced by the most recent build, in order.
  [[nodiscard]] auto BuiltChildren() const noexcept -> const std::vector<std::shared_ptr<Widget>>& {
    return children_;
  }

  // Schedules one rebuild. Safe before mount: the first mount always builds.
  void MarkNeedsBuild();

  [[nodiscard]] auto IsBuildDirty() const noexcept -> bool override {
    return dirty_;
  }

 protected:
  void OnMount() override;
  void OnUnmount() override;
  void BuildDirty() override;

  // Single-child build entry point. Override either BuildWidget() or
  // BuildWidgets(); when BuildWidgets() is overridden it takes precedence.
  virtual auto BuildWidget() -> std::shared_ptr<Widget>;
  // Multi-child build entry point. The default wraps BuildWidget(), so every
  // existing single-child subclass keeps working unchanged.
  virtual auto BuildWidgets() -> std::vector<std::shared_ptr<Widget>>;

  // Runs BuildWidget and installs its result. Bounded reentrancy: SetState
  // during a build defers to the next Build() pass rather than recursing.
  void BuildNow();

  [[nodiscard]] auto IsMounted() const noexcept -> bool {
    return mounted_;
  }

  std::shared_ptr<Widget> built_;
  bool mounted_ = false;

 private:
  bool building_ = false;
  bool rebuild_requested_ = false;
  bool dirty_ = false;
};

// State object owned by a StatefulWidget for as long as the widget is mounted.
// The widget (not the State) owns the widget tree node, so State holds only a
// non-owning owner pointer. Calling SetState before mount or after unmount is a
// no-op. State is destroyed on unmount; reattaching creates a fresh State.
//
// Override Build() for a single root child (the v0.1 API) or BuildChildren()
// for a list of siblings. BuildChildren() takes precedence when overridden.
class StateBase {
 public:
  StateBase() = default;
  virtual ~StateBase() = default;

  StateBase(const StateBase&) = delete;
  StateBase& operator=(const StateBase&) = delete;

  void SetState();

  [[nodiscard]] auto IsMounted() const noexcept -> bool {
    return mounted_;
  }

 protected:
  friend class StatefulWidget;
  friend class WidgetTree;

  virtual void InitState() {}

  virtual auto Build() -> std::shared_ptr<Widget> {
    return nullptr;
  }

  virtual auto BuildChildren() -> std::vector<std::shared_ptr<Widget>> {
    auto child = Build();
    if (child == nullptr) {
      return {};
    }
    return {std::move(child)};
  }

  virtual void Dispose() {}

  // Non-virtual bridge for StatefulWidget: Build() is the user override point
  // and lives on the non-template StateBase, avoiding a virtual member on the
  // State<W> class template.
  auto BuildWidget() -> std::shared_ptr<Widget> {
    return Build();
  }

  auto BuildWidgets() -> std::vector<std::shared_ptr<Widget>> {
    return BuildChildren();
  }

  [[nodiscard]] auto Owner() const noexcept -> StatefulWidget* {
    return owner_;
  }

 private:
  StatefulWidget* owner_ = nullptr;
  WidgetTree* tree_ = nullptr;
  bool mounted_ = false;
};

template <typename W>
class State : public StateBase {
 public:
  [[nodiscard]] auto Widget() -> W& {
    return *static_cast<W*>(Owner());
  }
};

// A widget that owns a StateBase and rebuilds when the state calls SetState.
// CreateState runs at mount time, after shared ownership exists.
class StatefulWidget : public BuildableWidget {
 public:
  ~StatefulWidget() override;

 protected:
  void OnMount() override;
  void OnUnmount() override;
  auto BuildWidget() -> std::shared_ptr<Widget> override;
  auto BuildWidgets() -> std::vector<std::shared_ptr<Widget>> override;

  // State access for subclasses that expose imperative commands (for example
  // a controller method calling SetState). Returns null before mount.
  [[nodiscard]] auto StateObject() noexcept -> StateBase* {
    return state_.get();
  }

 private:
  friend class StateBase;
  friend class WidgetTree;

  virtual auto CreateState() -> std::unique_ptr<StateBase> = 0;
  void RequestBuild();
  std::unique_ptr<StateBase> state_;
};

// A widget whose only state is the child produced by Build(). Build runs once
// on mount and again after MarkNeedsBuild; there is no State object.
class StatelessWidget : public BuildableWidget {
 protected:
  virtual auto Build() -> std::shared_ptr<Widget> {
    return nullptr;
  }

  virtual auto BuildChildren() -> std::vector<std::shared_ptr<Widget>> {
    auto child = Build();
    if (child == nullptr) {
      return {};
    }
    return {std::move(child)};
  }

  auto BuildWidget() -> std::shared_ptr<Widget> final {
    return Build();
  }

  auto BuildWidgets() -> std::vector<std::shared_ptr<Widget>> final {
    return BuildChildren();
  }
};

// Application-level widget registry. A factory creates a widget by name; the
// registry is populated during startup and read by the UI thread.
class WidgetRegistry {
 public:
  using Factory = std::function<std::shared_ptr<Widget>()>;

  static auto Instance() -> WidgetRegistry&;

  auto Register(std::string name, Factory factory) -> WidgetRegistry&;
  auto RegisterIfAbsent(std::string name, Factory factory) -> WidgetRegistry&;

  template <typename T>
  auto Register(std::string name) -> WidgetRegistry& {
    static_assert(std::is_base_of_v<Widget, T>, "registered types must derive from Widget");
    return Register(std::move(name), [] { return std::make_shared<T>(); });
  }

  template <typename T>
  auto RegisterIfAbsent(std::string name) -> WidgetRegistry& {
    static_assert(std::is_base_of_v<Widget, T>, "registered types must derive from Widget");
    return RegisterIfAbsent(std::move(name), [] { return std::make_shared<T>(); });
  }

  [[nodiscard]] auto Create(std::string_view name) const -> std::shared_ptr<Widget>;
  [[nodiscard]] auto Contains(std::string_view name) const -> bool;

 private:
  struct TransparentHash {
    // Required spelling for standard-library heterogeneous lookup.
    // NOLINTNEXTLINE(readability-identifier-naming)
    using is_transparent = void;

    auto operator()(std::string_view value) const noexcept -> std::size_t {
      return std::hash<std::string_view>{}(value);
    }

    auto operator()(const std::string& value) const noexcept -> std::size_t {
      return (*this)(std::string_view{value});
    }
  };

  struct TransparentEqual {
    // Required spelling for standard-library heterogeneous lookup.
    // NOLINTNEXTLINE(readability-identifier-naming)
    using is_transparent = void;

    auto operator()(std::string_view left, std::string_view right) const noexcept -> bool {
      return left == right;
    }
  };

  WidgetRegistry() = default;
  std::unordered_map<std::string, Factory, TransparentHash, TransparentEqual> factories_;
};

}  // namespace lume
