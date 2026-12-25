module;

#include <algorithm>
#include <cmath>
#include <glog/logging.h>

module lume.widget;

import std;
import lume.core;
import lume.layout;
import lume.render;

namespace lume {
namespace {

// Focus fallback for unmounted widgets. Thread-local so detached focus never
// leaks between threads; mounted widgets use their owning WidgetTree.
auto DetachedFocusSlot() -> std::weak_ptr<Widget>& {
  thread_local std::weak_ptr<Widget> focused;
  return focused;
}

auto DetachedFocusRawSlot() -> Widget*& {
  thread_local Widget* focused = nullptr;
  return focused;
}

auto DetachedClickTargetSlot() -> Widget*& {
  thread_local Widget* target = nullptr;
  return target;
}

// Compatibility paint epoch for the current thread. Mounted widgets bump their
// tree's own SceneGeneration as well; see WidgetTree::Generation().
auto SceneGenerationSlot() -> SceneGeneration& {
  thread_local SceneGeneration generation;
  return generation;
}

// One compatibility-registry entry per tree created on this thread. `alive`
// expires when the tree is destroyed (including a contract-violating
// destruction on another thread), so the static helpers never dereference a
// dead tree even if its owner thread's registry could not be edited.
struct TreeRegistration {
  std::weak_ptr<int> alive;
  WidgetTree* tree = nullptr;
};

// Trees created on the current thread, in creation order. The compatibility
// static focus/click helpers search only this thread's trees; WidgetTree adds
// itself in its constructor and removes itself in its destructor. A tree
// belongs to the thread that constructs it, so there is no process-wide
// mutable registry shared between UI threads or tests.
auto TreeRegistry() -> std::vector<TreeRegistration>& {
  thread_local std::vector<TreeRegistration> trees;
  return trees;
}

// Drops registrations whose tree has been destroyed.
void PruneDeadTrees() {
  std::erase_if(TreeRegistry(),
                [](const TreeRegistration& entry) { return entry.alive.expired(); });
}

// Hash functor for Key-keyed sibling maps.
struct KeyHash {
  auto operator()(const Key& key) const noexcept -> std::size_t {
    return key.Hash();
  }
};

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

// Reasons a desired child entry was rejected by ReconcileChildren(). Kept as
// counts so one call produces one clear diagnostic instead of one log line per
// entry; debug builds throw the same detail as std::invalid_argument.
struct ChildRejections {
  std::size_t null_entries = 0;
  std::size_t self_entries = 0;
  std::size_t ancestor_entries = 0;
  std::size_t foreign_parent_entries = 0;
  std::size_t duplicate_entries = 0;
  // Children attached to a matched BuildableWidget shell. Such a widget owns
  // its children through its own Build(), so the shell's children cannot be
  // adopted; they are rejected rather than silently discarded with the shell.
  std::size_t buildable_shell_children = 0;

  [[nodiscard]] auto Total() const noexcept -> std::size_t {
    return null_entries + self_entries + ancestor_entries + foreign_parent_entries +
           duplicate_entries + buildable_shell_children;
  }

  [[nodiscard]] auto Describe() const -> std::string {
    std::string detail;
    const auto append = [&detail](std::string_view name, std::size_t count) {
      if (count == 0) {
        return;
      }
      if (!detail.empty()) {
        detail += ", ";
      }
      detail += name;
      detail += '=';
      detail += std::to_string(count);
    };
    append("null", null_entries);
    append("self", self_entries);
    append("ancestor", ancestor_entries);
    append("foreign_parent", foreign_parent_entries);
    append("duplicate", duplicate_entries);
    append("attached_children_on_buildable_shell", buildable_shell_children);
    return detail;
  }
};

}  // namespace

auto GlobalSceneGeneration() -> SceneGeneration& {
  return SceneGenerationSlot();
}

void MarkPaintDirty() noexcept {
  SceneGenerationSlot().MarkDirty();
}

auto Key::Hash() const noexcept -> std::size_t {
  return std::visit(
      [](const auto& value) -> std::size_t {
        using ValueType = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<ValueType, std::monostate>) {
          return 0;
        } else if constexpr (std::is_same_v<ValueType, std::int64_t>) {
          return std::hash<std::int64_t>{}(value);
        } else {
          return std::hash<std::string>{}(value);
        }
      },
      value_);
}

auto Key::ToString() const -> std::string {
  return std::visit(
      [](const auto& value) -> std::string {
        using ValueType = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<ValueType, std::monostate>) {
          return "Key()";
        } else if constexpr (std::is_same_v<ValueType, std::int64_t>) {
          return "Key(" + std::to_string(value) + ")";
        } else {
          return "Key(\"" + value + "\")";
        }
      },
      value_);
}

Widget::Widget() : layout_(std::make_shared<LayoutNode>()) {}

Widget::~Widget() {
  // Notify the owning tree so focus/click/capture do not point into a
  // destroyed subtree. This hook only clears state and marks paint dirty; it
  // does not invoke virtual pointer-cancel hooks on the dying widget.
  if (tree_ != nullptr) {
    tree_->OnSubtreeDestroyed(this);
  }
  // Drop thread-local detached-slot registrations before the object goes away;
  // a stale pointer would make later identity comparisons ambiguous.
  if (DetachedFocusRawSlot() == this) {
    MarkPaintDirty();
    DetachedFocusSlot().reset();
    DetachedFocusRawSlot() = nullptr;
  }
  if (DetachedClickTargetSlot() == this) {
    DetachedClickTargetSlot() = nullptr;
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
  // Sibling keys are identities and must be unique. Reject a duplicate before
  // any layout or parent link is touched, so a failed attach leaves the tree
  // exactly as it was. (ReconcileChildren repeats this check for declarative
  // lists and for keys changed after attach.)
  if (child->key_.IsSet()) {
    for (const auto& sibling : children_) {
      if (sibling->key_ == child->key_) {
        throw std::invalid_argument("Duplicate key among sibling children: " +
                                    child->key_.ToString());
      }
    }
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

auto Widget::SetKey(Key key) -> Widget& {
  if (parent_raw_ != nullptr && key.IsSet()) {
    for (const auto& sibling : parent_raw_->children_) {
      if (sibling.get() != this && sibling->key_ == key) {
        throw std::invalid_argument("Duplicate key among sibling children: " + key.ToString());
      }
    }
  }
  key_ = std::move(key);
  return *this;
}

auto Widget::SetKey(std::string_view key) -> Widget& {
  return SetKey(Key{std::string{key}});
}

auto Widget::SetKey(std::int64_t key) -> Widget& {
  return SetKey(Key{key});
}

void Widget::UpdateFrom(const Widget& next) {
  // Copy every base configuration value through the normal setters so equal
  // values stay clean and changed ones raise the usual dirty flags. Callbacks
  // are deliberately not copied here: a callback set on the fresh shell may
  // capture that shell's `this`, which dies once the build returns. OnUpdate()
  // adopts declarative Options callbacks; callbacks set directly on the
  // retained object stay there. Derived widgets call this first and then copy
  // their own non-callback fields.
  SetWidth(next.style_width_);
  SetHeight(next.style_height_);
  SetMinWidth(next.style_min_width_);
  SetMaxWidth(next.style_max_width_);
  SetMinHeight(next.style_min_height_);
  SetMaxHeight(next.style_max_height_);
  SetFlexGrow(next.style_flex_grow_);
  SetFlexShrink(next.style_flex_shrink_);
  SetFlexBasis(next.style_flex_basis_);
  SetPadding(next.style_padding_);
  SetMargin(next.style_margin_);
  SetFlexDirection(next.style_flex_direction_);
  SetFlexWrap(next.style_flex_wrap_);
  SetJustifyContent(next.style_justify_content_);
  SetAlignItems(next.style_align_items_);
  if (next.style_align_self_.has_value()) {
    SetAlignSelf(*next.style_align_self_);
  } else if (style_align_self_.has_value()) {
    // Restore Taitank's "auto" align-self: the new configuration does not set
    // one, so a value from the previous build must not stick.
    style_align_self_.reset();
    layout_->ResetAlignSelf();
    MarkNeedsLayout();
  }
  SetVisible(next.visible_);
  SetFocusable(next.focusable_);
  SetClipToBounds(next.clip_to_bounds_);
  SetBackground(next.background_);
  SetOpacity(next.opacity_);
  SetSemanticLabel(next.semantic_label_);
  SetSemanticRole(next.semantic_role_);
  SetSemanticActions(next.semantic_actions_);
  SetSemanticFlags(next.semantic_flags_);
}

void Widget::OnUpdate(const Widget& next) {
  // Callbacks are not configuration copied by UpdateFrom(). The only callback
  // a rebuild may replace is one declared through Widget::Options (Build or
  // Apply): it was created by the caller's build function, not by the fresh
  // shell's constructor, so it cannot capture the shell's `this`. A callback
  // installed directly on the retained widget (constructor SetOnClick, an
  // imperative SetOnClick, or OnMount) is left untouched.
  if (next.on_click_configured_) {
    on_click_ = next.on_click_;
    on_click_configured_ = true;
  } else if (on_click_configured_) {
    // The new configuration does not declare a callback; a declarative one
    // from the previous build must not stick. Imperative callbacks are kept.
    on_click_ = nullptr;
    on_click_configured_ = false;
  }
}

auto Widget::TypeId() const noexcept -> const void* {
  return TypeTag<Widget>();
}

void Widget::ReportInvalidChildren(std::size_t count, const std::string& detail) {
  if (count == 0) {
    return;
  }
  invalid_child_attempts_ += count;
  if (tree_ != nullptr) {
    tree_->invalid_child_attempts_ += count;
  }
  // First rejected entry, then at most one warning per interval of rejected
  // entries, so a build that keeps producing invalid children cannot flood the
  // log on every frame.
  const bool should_log =
      invalid_child_warnings_ == 0 ||
      invalid_child_attempts_ - last_invalid_child_warning_attempt_ >= kInvalidChildWarningInterval;
  if (should_log) {
    last_invalid_child_warning_attempt_ = invalid_child_attempts_;
    ++invalid_child_warnings_;
    if (tree_ != nullptr) {
      ++tree_->invalid_child_warnings_;
    }
    LOG(WARNING) << "ReconcileChildren rejected " << count << " invalid child entr"
                 << (count == 1 ? "y" : "ies") << " (" << detail
                 << "); total rejected=" << invalid_child_attempts_
                 << ", further warnings are limited to one every " << kInvalidChildWarningInterval
                 << " rejected entries";
  }
  // Debug builds surface the programming error immediately; release builds
  // keep the diagnostic above and continue fail-closed by dropping the entry.
  if (WidgetTree::BuildErrorsPropagate()) {
    throw std::invalid_argument("ReconcileChildren rejected invalid children: " + detail);
  }
}

void Widget::TakeShellChildren(Widget& shell, std::vector<std::shared_ptr<Widget>>* out) {
  out->reserve(out->size() + shell.children_.size());
  for (auto& child : shell.children_) {
    // The shell is unmounted and about to be destroyed. Detach each child from
    // its layout node (so the dying node cannot clear a parent link that has
    // since been installed in the retained tree) and clear the back-pointer.
    shell.layout_->RemoveChild(child->layout_);
    if (child->parent_raw_ == &shell) {
      child->parent_.reset();
      child->parent_raw_ = nullptr;
    }
    out->push_back(std::move(child));
  }
  shell.children_.clear();
  shell.children_adopted_ = true;
}

auto Widget::ReconcileChildren(std::vector<std::shared_ptr<Widget>> desired) -> Widget& {
  // --- 1. Sanitise the desired list ---------------------------------------
  // Invalid entries are rejected and diagnosed instead of silently dropped:
  // null, this widget itself, an ancestor, a widget owned by another parent,
  // and duplicate pointers. "Already mine" entries are retained children
  // returned by the caller for reordering and are valid (once each). Every
  // rejection is counted, logged through a rate-limited WARNING, and throws in
  // debug builds before any tree state is touched.
  ChildRejections rejections;
  std::vector<std::shared_ptr<Widget>> incoming;
  incoming.reserve(desired.size());
  for (auto& candidate : desired) {
    if (candidate == nullptr) {
      ++rejections.null_entries;
      continue;
    }
    if (candidate.get() == this) {
      ++rejections.self_entries;
      continue;
    }
    bool is_ancestor = false;
    for (Widget* walk = this; walk != nullptr; walk = walk->ParentRaw()) {
      if (walk == candidate.get()) {
        is_ancestor = true;
        break;
      }
    }
    if (is_ancestor) {
      ++rejections.ancestor_entries;
      continue;
    }
    if (candidate->ParentRaw() != nullptr && candidate->ParentRaw() != this) {
      ++rejections.foreign_parent_entries;
      continue;
    }
    if (std::ranges::find(incoming, candidate) != incoming.end()) {
      ++rejections.duplicate_entries;
      continue;
    }
    incoming.push_back(std::move(candidate));
  }
  if (rejections.Total() != 0) {
    ReportInvalidChildren(rejections.Total(), rejections.Describe());
  }

  // --- 2. Validate keys before touching anything ---------------------------
  // Duplicate sibling keys are a programming error. Rejecting them up front
  // makes the failure deterministic, leaves the tree exactly as it was, and
  // rules out ambiguous matching.
  {
    std::unordered_map<Key, std::size_t, KeyHash> desired_keys;
    for (std::size_t index = 0; index < incoming.size(); ++index) {
      const Key& key = incoming[index]->GetKey();
      if (!key.IsSet()) {
        continue;
      }
      if (!desired_keys.emplace(key, index).second) {
        throw std::invalid_argument("Duplicate key among sibling children: " + key.ToString());
      }
    }
  }

  struct OldEntry {
    std::shared_ptr<Widget> widget;
    bool matched = false;
  };

  std::vector<OldEntry> old;
  old.reserve(children_.size());
  std::unordered_map<Key, std::size_t, KeyHash> keyed_old;
  for (const auto& child : children_) {
    const std::size_t index = old.size();
    old.push_back(OldEntry{child, false});
    const Key& key = child->GetKey();
    if (!key.IsSet()) {
      continue;
    }
    if (!keyed_old.emplace(key, index).second) {
      throw std::invalid_argument("Duplicate key among sibling children: " + key.ToString());
    }
  }

  // --- 3. Match each desired entry to a retained child -----------------------
  // Matching is a separate pass from mutation so a diagnosed invalid entry
  // (for example attached children on a matched BuildableWidget shell) fails
  // before any retained widget is reconfigured.
  std::vector<std::shared_ptr<Widget>> resolved(incoming.size());
  std::vector<std::size_t> matched_index(incoming.size(), old.size());
  std::vector<std::shared_ptr<Widget>> added;
  const auto same_type = [](const Widget& left, const Widget& right) {
    return left.TypeId() == right.TypeId();
  };
  for (std::size_t index = 0; index < incoming.size(); ++index) {
    const std::shared_ptr<Widget>& candidate = incoming[index];
    if (candidate->ParentRaw() == this) {
      // An existing child returned for reordering: no configuration refresh,
      // no remount. It matches itself.
      const auto entry = std::ranges::find(old, candidate.get(),
                                           [](const OldEntry& item) { return item.widget.get(); });
      if (entry != old.end()) {
        entry->matched = true;
      }
      resolved[index] = candidate;
      continue;
    }
    // Fresh shell: ParentRaw() is nullptr (foreign parents were rejected).
    std::size_t match = old.size();
    if (candidate->GetKey().IsSet()) {
      const auto found = keyed_old.find(candidate->GetKey());
      if (found != keyed_old.end() && !old[found->second].matched &&
          same_type(*old[found->second].widget, *candidate)) {
        match = found->second;
      }
    } else {
      // Unkeyed: prefer the same position, then the first unmatched unkeyed
      // child of the same TypeId. This keeps a stateful child alive when
      // siblings are inserted before or removed around it, while a type change
      // at a position still remounts that position.
      const auto eligible = [&old, &candidate, &same_type](std::size_t position) {
        return !old[position].matched && !old[position].widget->GetKey().IsSet() &&
               same_type(*old[position].widget, *candidate);
      };
      if (index < old.size() && eligible(index)) {
        match = index;
      } else {
        for (std::size_t position = 0; position < old.size(); ++position) {
          if (eligible(position)) {
            match = position;
            break;
          }
        }
      }
    }
    if (match == old.size()) {
      // No retained counterpart: mount the fresh subtree below.
      added.push_back(candidate);
      resolved[index] = candidate;
      continue;
    }
    old[match].matched = true;
    matched_index[index] = match;
  }

  // A BuildableWidget owns its children through its own Build(); children
  // attached to a matched fresh shell can be neither adopted nor preserved, so
  // reject them through the same diagnostics instead of discarding them with
  // the shell.
  for (std::size_t index = 0; index < incoming.size(); ++index) {
    if (matched_index[index] == old.size()) {
      continue;
    }
    const Widget& retained = *old[matched_index[index]].widget;
    if (retained.IsBuildable() && !incoming[index]->children_.empty()) {
      rejections.buildable_shell_children += incoming[index]->children_.size();
    }
  }
  if (rejections.buildable_shell_children != 0) {
    ReportInvalidChildren(rejections.buildable_shell_children, rejections.Describe());
  }

  // Reuse the retained widget: refresh its configuration and callbacks and,
  // for plain container widgets, adopt the shell's children declaratively. A
  // BuildableWidget keeps the children of its own last build.
  for (std::size_t index = 0; index < incoming.size(); ++index) {
    if (matched_index[index] == old.size()) {
      continue;
    }
    const std::shared_ptr<Widget>& candidate = incoming[index];
    std::shared_ptr<Widget> retained = old[matched_index[index]].widget;
    if (!retained->IsBuildable()) {
      std::vector<std::shared_ptr<Widget>> shell_children;
      shell_children.reserve(candidate->children_.size());
      TakeShellChildren(*candidate, &shell_children);
      retained->UpdateFrom(*candidate);
      retained->OnUpdate(*candidate);
      retained->ReconcileChildren(std::move(shell_children));
    } else {
      retained->UpdateFrom(*candidate);
      retained->OnUpdate(*candidate);
    }
    resolved[index] = std::move(retained);
  }

  // Fast path: exact same retained objects in the same order and nothing new.
  // UpdateFrom may already have marked dirty flags through its setters.
  if (added.empty() && resolved.size() == children_.size() &&
      std::ranges::equal(resolved, children_)) {
    return *this;
  }

  // --- 4. Reorder the layout tree first; roll back if any insert is refused --
  for (const auto& child : children_) {
    layout_->RemoveChild(child->layout_);
  }
  bool layout_ok = true;
  for (std::size_t index = 0; index < resolved.size(); ++index) {
    if (!layout_->InsertChild(resolved[index]->layout_, static_cast<std::uint32_t>(index))) {
      layout_ok = false;
      break;
    }
  }
  if (!layout_ok) {
    // Cannot happen for a well-formed non-measured parent (for example
    // ReconcileChildren on a measured Text leaf); restore the old child order
    // and leave the widget tree untouched.
    for (const auto& child : resolved) {
      layout_->RemoveChild(child->layout_);
    }
    for (std::size_t index = 0; index < children_.size(); ++index) {
      (void)layout_->InsertChild(children_[index]->layout_, static_cast<std::uint32_t>(index));
    }
    return *this;
  }

  // --- 5. Commit the widget-level order --------------------------------------
  children_ = resolved;
  for (const auto& entry : old) {
    if (entry.matched) {
      continue;
    }
    // Notify while the parent chain is still intact so focus, click target,
    // capture, and queued builds inside the removed subtree are cleared.
    if (tree_ != nullptr) {
      tree_->OnSubtreeDetached(entry.widget.get());
    }
  }
  for (const auto& entry : old) {
    if (entry.matched) {
      continue;
    }
    entry.widget->parent_.reset();
    entry.widget->parent_raw_ = nullptr;
    entry.widget->AdoptTree(nullptr);
  }
  for (const auto& child : added) {
    child->parent_ = weak_from_this();
    child->parent_raw_ = this;
    child->AdoptChildren();
    child->AdoptTree(tree_);
    if (tree_ != nullptr) {
      tree_->OnSubtreeAttached(child.get());
    }
  }
  MarkNeedsLayout();
  return *this;
}

void Widget::MarkPaintDirty() noexcept {
  if (tree_ != nullptr) {
    tree_->MarkPaintDirty();
  } else {
    lume::MarkPaintDirty();
  }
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
  // A callback installed directly on this instance belongs to this instance;
  // reconciliation will never replace it with a rebuilt shell's callback.
  on_click_configured_ = false;
  return *this;
}

auto Widget::SetSemanticLabel(std::string label) -> Widget& {
  semantic_label_ = std::move(label);
  return *this;
}

auto Widget::SetSemanticRole(SemanticRole role) -> Widget& {
  semantic_role_ = role;
  return *this;
}

auto Widget::SetSemanticActions(SemanticAction actions) -> Widget& {
  semantic_actions_ = actions;
  return *this;
}

auto Widget::SetSemanticFlags(SemanticFlag flags) -> Widget& {
  semantic_flags_ = flags;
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
  if (DetachedFocusRawSlot() == this) {
    return;
  }
  MarkPaintDirty();
  DetachedFocusSlot() = weak_from_this();
  DetachedFocusRawSlot() = this;
}

void Widget::ReleaseFocus() {
  if (tree_ != nullptr) {
    if (tree_->IsFocused(this)) {
      tree_->ClearFocus();
    }
    return;
  }
  if (DetachedFocusRawSlot() != this) {
    return;
  }
  MarkPaintDirty();
  DetachedFocusSlot().reset();
  DetachedFocusRawSlot() = nullptr;
}

void Widget::ClearFocus() {
  // Compatibility entry point: clear focus in every tree on this thread and in
  // the thread-local detached slot. Mounted callers should use their tree.
  PruneDeadTrees();
  for (const auto& entry : TreeRegistry()) {
    entry.tree->ClearFocus();
  }
  if (DetachedFocusRawSlot() == nullptr) {
    return;
  }
  // Static context: bump the thread-local compatibility epoch directly.
  lume::MarkPaintDirty();
  DetachedFocusSlot().reset();
  DetachedFocusRawSlot() = nullptr;
}

auto Widget::Focused() -> std::shared_ptr<Widget> {
  // Compatibility entry point: search trees created on this thread, then the
  // thread-local detached slot. New code should use WidgetTree::Focused().
  PruneDeadTrees();
  for (const auto& entry : TreeRegistry()) {
    if (auto focused = entry.tree->Focused(); focused != nullptr) {
      return focused;
    }
  }
  return DetachedFocusSlot().lock();
}

auto Widget::IsFocused(const Widget* widget) noexcept -> bool {
  if (widget == nullptr) {
    return false;
  }
  if (widget->tree_ != nullptr) {
    return widget->tree_->IsFocused(widget);
  }
  return DetachedFocusRawSlot() == widget;
}

void Widget::SetClickTarget(Widget* widget) noexcept {
  PruneDeadTrees();
  if (widget == nullptr) {
    DetachedClickTargetSlot() = nullptr;
    for (const auto& entry : TreeRegistry()) {
      entry.tree->SetClickTarget(nullptr);
    }
    return;
  }
  if (widget->tree_ != nullptr) {
    // Keep the detached slot from shadowing a tree-owned target.
    DetachedClickTargetSlot() = nullptr;
    widget->tree_->SetClickTarget(widget);
    return;
  }
  DetachedClickTargetSlot() = widget;
}

auto Widget::ClickTarget() noexcept -> Widget* {
  PruneDeadTrees();
  for (const auto& entry : TreeRegistry()) {
    if (Widget* target = entry.tree->ClickTarget(); target != nullptr) {
      return target;
    }
  }
  return DetachedClickTargetSlot();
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
      // A second pointer pressing the same widget is ignored until the first
      // releases: press state is single-owner, so two fingers on different
      // widgets stay independent instead of overwriting each other's press.
      if (pressed_ && event.pointer_id != press_pointer_id_) {
        return false;
      }
      pressed_ = true;
      press_pointer_id_ = event.pointer_id;
      if (focusable_) {
        RequestFocus();
      }
    }
    return false;
  }
  if (event.action == PointerAction::kUp) {
    if (!pressed_ || event.pointer_id != press_pointer_id_) {
      return false;
    }
    pressed_ = false;
    press_pointer_id_ = 0;
    if (!bounds_.Contains(point)) {
      return false;
    }
    // Each pointer has its own click target, so a release for pointer N only
    // clicks when this widget was selected on pointer N's down.
    const bool is_click_target = tree_ != nullptr ? tree_->ClickTarget(event.pointer_id) == this
                                                  : DetachedClickTargetSlot() == this;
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
  press_pointer_id_ = 0;
}

void Widget::OnPointerCancel(const PointerEvent& event) {
  // Backward-compatible default: forward to the legacy hook, except when the
  // press this base class is tracking belongs to another pointer. A derived
  // widget that manages its own multi-pointer state overrides this form.
  if (pressed_ && event.pointer_id != press_pointer_id_) {
    return;
  }
  OnPointerCancel();
}

void Widget::OnHoverEvent(bool /*entered*/) {}

void Widget::CollectSemantics(SemanticsNode& node) const {
  node.role = semantic_role_;
  if (!semantic_label_.empty()) {
    node.label = semantic_label_;
  }
  if (HasOnClick()) {
    node.actions |= SemanticAction::kTap;
  }
  if (focusable_) {
    node.actions |= SemanticAction::kFocus;
  }
  node.actions |= semantic_actions_;
  node.flags |= semantic_flags_;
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
    last_layout_stats_ = {};
    return;
  }
  // A changed root constraint or the first layout invalidates every cached
  // bound: Taitank may reflow descendants without marking them dirty at the
  // widget level, so the full pass covers root resizes.
  const bool force_full = !bounds_valid_ || width != layout_width_ || height != layout_height_;
  layout_->Layout(width, height);
  layout_width_ = width;
  layout_height_ = height;
  layout_dirty_ = false;
  LayoutStats stats;
  UpdateBounds(0.0F, 0.0F, force_full, &stats);
  bounds_valid_ = true;
  last_layout_stats_ = stats;
}

void Widget::UpdateBounds(float parent_left, float parent_top, bool force_full,
                          LayoutStats* stats) {
  const float left = parent_left + layout_->Left();
  const float top = parent_top + layout_->Top();
  bounds_ = Rect::FromOriginSize({left, top}, {layout_->Width(), layout_->Height()});
  layout_dirty_ = false;
  if (stats != nullptr) {
    ++stats->visited;
  }
  // A scroll container clamps its offset here, after this widget's new bounds
  // (the viewport) and its children's new Taitank rects are known and before
  // those children receive their absolute bounds below.
  BeforeChildrenLayout();
  const Point children_offset = ChildContentOffset();
  const float children_left = left + children_offset.x;
  const float children_top = top + children_offset.y;
  for (const auto& child : children_) {
    if (!force_full) {
      // Skip clean subtrees whose parent-relative position did not move: their
      // absolute bounds are unchanged, and nothing below them dirtied layout.
      // This is what makes a leaf-dirty pass proportional to the dirty path
      // rather than to the number of clean descendants.
      const float child_left = children_left + child->layout_->Left();
      const float child_top = children_top + child->layout_->Top();
      const Rect child_bounds = Rect::FromOriginSize(
          {child_left, child_top}, {child->layout_->Width(), child->layout_->Height()});
      if (!child->layout_dirty_ && child->bounds_ == child_bounds) {
        if (stats != nullptr) {
          ++stats->skipped_subtrees;
        }
        continue;
      }
    }
    child->UpdateBounds(children_left, children_top, force_full, stats);
  }
}

auto Widget::ChildLayoutRect(const Widget& child) const noexcept -> Rect {
  if (child.layout_ == nullptr) {
    return {};
  }
  return Rect::FromOriginSize({child.layout_->Left(), child.layout_->Top()},
                              {child.layout_->Width(), child.layout_->Height()});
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
  owner_thread_ = std::this_thread::get_id();
  alive_ = std::make_shared<int>(0);
  // The mouse route always exists so legacy no-argument accessors (and
  // WidgetTree::SetClickTarget) never allocate on the steady path.
  pointers_.push_back(PointerState{0, nullptr, nullptr});
  TreeRegistry().push_back(TreeRegistration{alive_, this});
}

WidgetTree::~WidgetTree() {
  if (!IsOwnerThread()) {
    // Contract violation: count it, but still tear the tree down safely.
    thread_violations_.fetch_add(1, std::memory_order_relaxed);
  }
  UnmountInternal();
  // Expire the liveness token first so any foreign-thread registry entry is
  // recognised as dead even though it cannot be erased from this thread.
  alive_.reset();
  if (IsOwnerThread()) {
    std::erase_if(TreeRegistry(),
                  [this](const TreeRegistration& entry) { return entry.tree == this; });
  }
}

auto WidgetTree::CheckThread() const noexcept -> bool {
  if (std::this_thread::get_id() == owner_thread_) {
    return true;
  }
  thread_violations_.fetch_add(1, std::memory_order_relaxed);
  return false;
}

void WidgetTree::MarkPaintDirty() noexcept {
  if (!CheckThread()) {
    return;
  }
  generation_.MarkDirty();
  // Keep the thread-local compatibility epoch (and therefore the application
  // frame loop) observing every tree paint change.
  lume::MarkPaintDirty();
}

auto WidgetTree::Generation() const noexcept -> std::uint64_t {
  if (!CheckThread()) {
    return 0;
  }
  return generation_.Value();
}

auto WidgetTree::PendingBuilds() const noexcept -> std::size_t {
  if (!CheckThread()) {
    return 0;
  }
  return dirty_.size();
}

void WidgetTree::Mount(std::shared_ptr<Widget> root) {
  if (!CheckThread()) {
    return;
  }
  UnmountInternal();
  if (root == nullptr) {
    return;
  }
  root_ = std::move(root);
  // Repair Parent() links for trees assembled inside constructors and
  // associate the whole subtree with this tree before any dispatch runs.
  root_->AdoptTree(this);
  try {
    MountSubtree(root_.get());
  } catch (const std::exception& error) {
    if (BuildErrorsPropagate()) {
      throw;
    }
    RecordBuildError(std::string{"widget mount failed: "} + error.what());
  } catch (...) {
    if (BuildErrorsPropagate()) {
      throw;
    }
    RecordBuildError("widget mount failed: unknown exception");
  }
}

void WidgetTree::Unmount() {
  if (!CheckThread()) {
    return;
  }
  UnmountInternal();
}

void WidgetTree::UnmountInternal() {
  // A new mount/unmount starts with a fresh build-error latch. BuildErrors()
  // stays cumulative for the tree's lifetime; Mount() clears the latch at the
  // start of every run, and Unmount() clears it when the tree is detached.
  build_error_.clear();
  CancelAllPointers();
  pointers_.clear();
  // Clearing hover before focus/routing state lets a hovered Button drop its
  // hover paint; a remount then starts with no stale hover visual.
  ClearHover(true);
  if (focused_raw_ != nullptr) {
    ClearFocusInternal();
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
  if (!CheckThread()) {
    return false;
  }
  if (event.action == PointerAction::kDown) {
    // A new down starts a fresh gesture for this pointer only; gestures owned
    // by other pointers stay in flight so two contacts can drag at once.
    CancelPointer(event.pointer_id);
    if (root_ == nullptr) {
      return false;
    }
    auto target = root_->HitTest({event.x, event.y});
    if (target == nullptr) {
      return false;
    }
    auto& route = PointerRoute(event.pointer_id);
    route.capture = target;
    route.click_target = nullptr;
    // The shared_ptr chain is pinned before any callback runs, so a callback
    // may remove the target (or an ancestor) and bubbling still completes
    // safely. The nearest ancestor with a click callback becomes the target.
    auto chain = BuildChain(target);
    for (const auto& widget : chain.View()) {
      if (widget->HasOnClick()) {
        route.click_target = widget.get();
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

  auto* route = FindPointer(event.pointer_id);
  if (route == nullptr || route->capture == nullptr) {
    // No capture for this pointer: an uncaptured mouse move drives hover. A
    // captured move (including one outside the field during a drag) never
    // changes hover, and non-mouse pointers do not hover.
    if (event.action == PointerAction::kMove && event.pointer_id == 0) {
      const std::uint64_t generation_before = generation_.Value();
      const bool hover_changed = UpdateHover(event);
      // Report the move as handled only when a hover handler actually changed
      // painted output (bumped the generation). A hover target change on a
      // widget that does not paint a hover state needs no frame.
      return hover_changed && generation_.Value() != generation_before;
    }
    return false;
  }
  auto target = route->capture;
  auto chain = BuildChain(target);
  bool handled = false;
  for (const auto& widget : chain.View()) {
    if (widget->OnPointerEvent(event)) {
      handled = true;
      break;
    }
  }
  if (event.action == PointerAction::kUp) {
    // A callback or a detach/hide lifecycle hook may have cancelled this
    // pointer's gesture (or started a new one) while the chain ran. Re-find
    // the route instead of trusting the pointer captured before callbacks; the
    // vector may have reallocated. Clear state before invoking cancel hooks so
    // no tree member is read after they run. Other pointers are untouched.
    auto* current = FindPointer(event.pointer_id);
    if (current != nullptr && current->capture == target) {
      current->click_target = nullptr;
      current->capture.reset();
      for (const auto& widget : chain.View()) {
        widget->OnPointerCancel(event);
      }
    } else if (current != nullptr && current->capture == nullptr) {
      current->click_target = nullptr;
    }
  }
  return handled;
}

auto WidgetTree::UpdateHover(const PointerEvent& event) -> bool {
  auto target = root_ == nullptr ? std::shared_ptr<Widget>{} : root_->HitTest({event.x, event.y});
  if (target.get() == hovered_raw_) {
    return false;
  }
  auto previous = std::move(hovered_);
  hovered_ = target;
  hovered_raw_ = target.get();
  if (previous != nullptr) {
    previous->OnHoverEvent(false);
  }
  // A leave callback may remove or hide the new target (which clears hovered_
  // through a lifecycle hook) or dispatch another hover change. Only deliver
  // enter while this target is still the hovered widget.
  if (target != nullptr && hovered_raw_ == target.get()) {
    target->OnHoverEvent(true);
  }
  return true;
}

void WidgetTree::ClearHover(bool notify) {
  if (hovered_raw_ == nullptr && hovered_ == nullptr) {
    return;
  }
  auto previous = std::move(hovered_);
  hovered_.reset();
  hovered_raw_ = nullptr;
  if (notify && previous != nullptr) {
    previous->OnHoverEvent(false);
  }
}

auto WidgetTree::DispatchKey(const KeyEvent& event) -> bool {
  if (!CheckThread()) {
    return false;
  }
  // Pin the focused widget: a key callback may clear focus, remove the widget,
  // or replace it in the tree. No tree member is touched after the callback.
  auto target = focused_.lock();
  if (target == nullptr) {
    return false;
  }
  return target->OnKeyEvent(event);
}

void WidgetTree::RequestFocus(Widget* widget) {
  if (!CheckThread()) {
    return;
  }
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
  if (!CheckThread()) {
    return;
  }
  ClearFocusInternal();
}

void WidgetTree::ClearFocusInternal() noexcept {
  if (focused_raw_ == nullptr) {
    return;
  }
  MarkPaintDirty();
  focused_.reset();
  focused_raw_ = nullptr;
}

auto WidgetTree::Focused() const noexcept -> std::shared_ptr<Widget> {
  if (!CheckThread()) {
    return nullptr;
  }
  if (focused_raw_ == nullptr) {
    return nullptr;
  }
  return focused_.lock();
}

auto WidgetTree::IsFocused(const Widget* widget) const noexcept -> bool {
  if (!CheckThread()) {
    return false;
  }
  return widget != nullptr && focused_raw_ == widget;
}

void WidgetTree::SetClickTarget(Widget* widget) noexcept {
  SetClickTarget(0U, widget);
}

void WidgetTree::SetClickTarget(std::uint32_t pointer_id, Widget* widget) noexcept {
  if (!CheckThread()) {
    return;
  }
  auto* route = FindPointer(pointer_id);
  if (route != nullptr) {
    route->click_target = widget;
  } else if (widget != nullptr) {
    // The constructor always creates the mouse route, so this only runs for a
    // future pointer id; keep the assignment safe for that case.
    pointers_.push_back(PointerState{pointer_id, nullptr, widget});
  }
}

auto WidgetTree::ClickTarget() const noexcept -> Widget* {
  return ClickTarget(0U);
}

auto WidgetTree::ClickTarget(std::uint32_t pointer_id) const noexcept -> Widget* {
  if (!CheckThread()) {
    return nullptr;
  }
  const auto* route = FindPointer(pointer_id);
  return route == nullptr ? nullptr : route->click_target;
}

auto WidgetTree::PointerCapture() const noexcept -> std::shared_ptr<Widget> {
  return PointerCapture(0U);
}

auto WidgetTree::PointerCapture(std::uint32_t pointer_id) const noexcept
    -> std::shared_ptr<Widget> {
  if (!CheckThread()) {
    return nullptr;
  }
  const auto* route = FindPointer(pointer_id);
  return route == nullptr ? nullptr : route->capture;
}

auto WidgetTree::Hovered() const noexcept -> std::shared_ptr<Widget> {
  if (!CheckThread()) {
    return nullptr;
  }
  return hovered_;
}

void WidgetTree::OnSubtreeDetached(Widget* subtree) {
  if (subtree == nullptr || !CheckThread()) {
    return;
  }
  if (IsInSubtree(focused_raw_, subtree)) {
    ClearFocus();
  }
  // Removing a captured target aborts its gesture; clear tree state before
  // running cancel hooks on the pinned chains. Other pointers keep their
  // captures unless they too point into the subtree.
  CancelPointersInSubtree(subtree, true);
  if (hovered_raw_ != nullptr && IsInSubtree(hovered_raw_, subtree)) {
    ClearHover(true);
  }
  DiscardQueuedSubtree(subtree);
  UnmountSubtree(subtree);
}

void WidgetTree::OnSubtreeDestroyed(Widget* subtree) {
  if (subtree == nullptr || !CheckThread()) {
    return;
  }
  if (IsInSubtree(focused_raw_, subtree)) {
    ClearFocus();
  }
  // The dying subtree must not receive virtual callbacks; just drop its routes.
  CancelPointersInSubtree(subtree, false);
  if (hovered_raw_ != nullptr && IsInSubtree(hovered_raw_, subtree)) {
    ClearHover(false);
  }
  DiscardQueuedSubtree(subtree);
  UnmountSubtree(subtree);
}

void WidgetTree::OnSubtreeHidden(Widget* subtree) {
  if (subtree == nullptr || !CheckThread()) {
    return;
  }
  if (IsInSubtree(focused_raw_, subtree)) {
    ClearFocus();
  }
  CancelPointersInSubtree(subtree, true);
  if (hovered_raw_ != nullptr && IsInSubtree(hovered_raw_, subtree)) {
    ClearHover(true);
  }
}

void WidgetTree::OnSubtreeAttached(Widget* subtree) {
  if (subtree == nullptr || subtree->tree_ != this || !CheckThread()) {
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
  if (!CheckThread()) {
    return 0;
  }
  // Snapshot the pass: nodes marked while this pass runs (for example SetState
  // from inside Build) wait for the next call. The cap keeps a pathological
  // Build loop from stalling the UI thread; deferred nodes stay queued.
  static constexpr std::size_t kMaxBuildsPerPass = 1024;
  const std::size_t pass = std::min(dirty_.size(), kMaxBuildsPerPass);
  std::size_t built = 0;
  bool failed = false;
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
    try {
      widget->BuildDirty();
    } catch (const std::exception& error) {
      // Debug builds keep the throw so developers see the bad key at once.
      // Release builds fail closed: latch the diagnostic, log it, stop this
      // pass (the failed widget is re-queued by BuildNow), and let the caller
      // observe BuildFailed().
      if (BuildErrorsPropagate()) {
        throw;
      }
      RecordBuildError(std::string{"widget build failed: "} + error.what());
      failed = true;
      break;
    } catch (...) {
      if (BuildErrorsPropagate()) {
        throw;
      }
      RecordBuildError("widget build failed: unknown exception");
      failed = true;
      break;
    }
    ++built;
  }
  if (!failed && pass > 0 && built == pass) {
    // A later pass built everything it queued: the caller fixed the build, so
    // the latched failure is cleared. BuildErrors() stays cumulative.
    build_error_.clear();
  }
  return built;
}

void WidgetTree::RecordBuildError(std::string message) {
  if (message.empty()) {
    message = "widget build failed: unknown error";
  }
  // First error wins: BuildError() keeps the first diagnostic while later
  // failures only increment the count and are logged with their own message.
  if (build_error_.empty()) {
    build_error_ = message;
  }
  ++build_errors_;
  LOG(ERROR) << message;
}

void WidgetTree::PaintErrorBar(PaintContext& context, float width, float height) const {
  if (build_error_.empty() || !(width > 0.0F) || !(height > 0.0F)) {
    return;
  }
  // A full-width strip at the bottom of the viewport. It uses only DrawRect and
  // DrawText, so it needs no widget, layout, or font metrics from the broken
  // tree.
  const float bar_height = std::min(48.0F, height);
  const Rect bar{0.0F, height - bar_height, width, height};
  context.DrawRect(bar, Color::FromRgba8(126, 26, 26));
  std::string line = "Widget build error: ";
  constexpr std::size_t kMaxDiagnosticBytes = 240;
  if (build_error_.size() > kMaxDiagnosticBytes) {
    line.append(build_error_, 0, kMaxDiagnosticBytes);
    line += "...";
  } else {
    line += build_error_;
  }
  context.DrawText(line, {12.0F, bar.top + 14.0F}, 14.0F, Color::FromRgba8(255, 236, 236));
}

void WidgetTree::MarkNeedsBuild(Widget* widget) {
  if (widget == nullptr || widget->tree_ != this || !CheckThread()) {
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

auto WidgetTree::FindPointer(std::uint32_t pointer_id) noexcept -> PointerState* {
  for (auto& route : pointers_) {
    if (route.id == pointer_id) {
      return &route;
    }
  }
  return nullptr;
}

auto WidgetTree::FindPointer(std::uint32_t pointer_id) const noexcept -> const PointerState* {
  for (const auto& route : pointers_) {
    if (route.id == pointer_id) {
      return &route;
    }
  }
  return nullptr;
}

auto WidgetTree::PointerRoute(std::uint32_t pointer_id) -> PointerState& {
  if (auto* existing = FindPointer(pointer_id); existing != nullptr) {
    return *existing;
  }
  pointers_.push_back(PointerState{pointer_id, nullptr, nullptr});
  return pointers_.back();
}

void WidgetTree::CancelPointer(std::uint32_t pointer_id) {
  auto* route = FindPointer(pointer_id);
  if (route == nullptr || route->capture == nullptr) {
    return;
  }
  // Pin the chain and clear state before cancel hooks run; a hook may remove
  // widgets and reallocate the route vector, so the route is not touched again.
  auto chain = BuildChain(route->capture);
  route->capture.reset();
  route->click_target = nullptr;
  PointerEvent cancel;
  cancel.action = PointerAction::kUp;
  cancel.pointer_id = pointer_id;
  for (const auto& widget : chain.View()) {
    widget->OnPointerCancel(cancel);
  }
}

void WidgetTree::CancelAllPointers() {
  // Snapshot every live capture and its pinned chain before any cancel hook
  // runs, because a hook may add, remove, or cancel other pointers.
  std::vector<CancelledPointer> cancelled;
  for (auto& route : pointers_) {
    if (route.capture == nullptr) {
      route.click_target = nullptr;
      continue;
    }
    cancelled.push_back(CancelledPointer{route.id, BuildChain(route.capture)});
    route.capture.reset();
    route.click_target = nullptr;
  }
  for (auto& entry : cancelled) {
    PointerEvent cancel;
    cancel.action = PointerAction::kUp;
    cancel.pointer_id = entry.pointer_id;
    for (const auto& widget : entry.chain.View()) {
      widget->OnPointerCancel(cancel);
    }
  }
}

void WidgetTree::CancelPointersInSubtree(Widget* subtree, bool notify) {
  // Capture the pinned chains first, then clear every route that points into
  // the subtree. Cancel hooks run only after all state is cleared.
  std::vector<CancelledPointer> cancelled;
  for (auto& route : pointers_) {
    if (route.capture != nullptr && IsInSubtree(route.capture.get(), subtree)) {
      cancelled.push_back(CancelledPointer{route.id, BuildChain(route.capture)});
      route.capture.reset();
      route.click_target = nullptr;
    }
    if (IsInSubtree(route.click_target, subtree)) {
      route.click_target = nullptr;
    }
  }
  if (!notify) {
    return;
  }
  for (auto& entry : cancelled) {
    PointerEvent cancel;
    cancel.action = PointerAction::kUp;
    cancel.pointer_id = entry.pointer_id;
    for (const auto& widget : entry.chain.View()) {
      widget->OnPointerCancel(cancel);
    }
  }
}

auto WidgetTree::Semantics() const -> SemanticsSnapshot {
  SemanticsSnapshot snapshot;
  if (!CheckThread() || root_ == nullptr) {
    return snapshot;
  }
  CollectSemantics(root_.get(), snapshot);
  return snapshot;
}

void WidgetTree::CollectSemantics(Widget* widget, SemanticsSnapshot& snapshot) const {
  if (widget == nullptr || !widget->visible_ || widget->semantic_role_ == SemanticRole::kNone) {
    return;
  }
  const std::size_t index = snapshot.nodes.size();
  snapshot.nodes.emplace_back();
  {
    auto& node = snapshot.nodes[index];
    node.widget = widget;
    node.bounds = widget->bounds_;
    if (widget->focusable_) {
      node.flags |= SemanticFlag::kFocusable;
    }
    if (focused_raw_ == widget) {
      node.flags |= SemanticFlag::kFocused;
    }
    if (hovered_raw_ == widget) {
      node.flags |= SemanticFlag::kHovered;
    }
    widget->CollectSemantics(node);
  }
  for (const auto& child : widget->children_) {
    const std::size_t child_index = snapshot.nodes.size();
    CollectSemantics(child.get(), snapshot);
    // A direct child that is visible and not excluded emits exactly one node
    // at child_index; descendants emitted below it belong to that child.
    if (snapshot.nodes.size() > child_index) {
      snapshot.nodes[index].children.push_back(child_index);
    }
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
  if (options.key.has_value()) {
    SetKey(*options.key);
  }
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
    // Options callbacks are declarative configuration: they come from the
    // caller's build function, not from the shell's constructor, so OnUpdate()
    // may refresh them when the widget is rebuilt.
    on_click_ = *options.on_click;
    on_click_configured_ = true;
  }
  if (options.semantic_label.has_value()) {
    SetSemanticLabel(*options.semantic_label);
  }
  if (options.semantic_role.has_value()) {
    SetSemanticRole(*options.semantic_role);
  }
  if (options.semantic_actions.has_value()) {
    SetSemanticActions(*options.semantic_actions);
  }
  if (options.semantic_flags.has_value()) {
    SetSemanticFlags(*options.semantic_flags);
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
  std::vector<std::shared_ptr<Widget>> children;
  if (child != nullptr) {
    children.push_back(std::move(child));
  }
  return SetBuiltChildren(std::move(children));
}

auto BuildableWidget::SetBuiltChildren(std::vector<std::shared_ptr<Widget>> children)
    -> BuildableWidget& {
  // ReconcileChildren ignores invalid entries (null, self, ancestors, widgets
  // owned by another parent, duplicate pointers) and rejects duplicate sibling
  // keys before mutating anything.
  ReconcileChildren(std::move(children));
  built_ = children_.empty() ? nullptr : children_.front();
  return *this;
}

auto BuildableWidget::BuildWidget() -> std::shared_ptr<Widget> {
  return nullptr;
}

auto BuildableWidget::BuildWidgets() -> std::vector<std::shared_ptr<Widget>> {
  auto child = BuildWidget();
  if (child == nullptr) {
    return {};
  }
  return {std::move(child)};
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
  if (!children_.empty()) {
    // Detach every built child (single- or multi-child build) through the same
    // reconciliation path; OnUnmount hooks for children are idempotent.
    SetBuiltChildren({});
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
  try {
    std::vector<std::shared_ptr<Widget>> desired = BuildWidgets();
    // Keep building_ set while the result is reconciled: unmounting a removed
    // child runs Dispose, and a SetState aimed at this widget from there must
    // defer to the next pass instead of recursing.
    SetBuiltChildren(std::move(desired));
  } catch (...) {
    // A throwing Build (or a duplicate-key rejection) propagates out of
    // WidgetTree::Build. Leave the widget dirty and queued so a later pass can
    // retry, and reset the reentrancy guard.
    building_ = false;
    dirty_ = true;
    if (tree_ != nullptr) {
      tree_->MarkNeedsBuild(this);
    } else {
      MarkPaintDirty();
    }
    throw;
  }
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

auto StatefulWidget::BuildWidgets() -> std::vector<std::shared_ptr<Widget>> {
  if (state_ == nullptr) {
    return {};
  }
  return state_->BuildWidgets();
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
