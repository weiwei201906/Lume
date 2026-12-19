#include "test_support.h"

import std;
import lume;

namespace {

// A widget that builds its child tree from its constructor, before
// weak_from_this() is usable. The first layout must repair the parent links.
class ConstructorTree : public lume::Widget {
 public:
  ConstructorTree() {
    child_ = std::make_shared<lume::Widget>();
    AddChild(child_);
  }

  [[nodiscard]] auto Child() const noexcept -> const std::shared_ptr<lume::Widget>& {
    return child_;
  }

 private:
  std::shared_ptr<lume::Widget> child_;
};

auto BumpedBy(const std::function<void()>& action) -> bool {
  const std::uint64_t before = lume::GlobalSceneGeneration().Value();
  action();
  return lume::GlobalSceneGeneration().Value() != before;
}

auto MakePointer(lume::PointerAction action, float x, float y) -> lume::PointerEvent {
  lume::PointerEvent event;
  event.action = action;
  event.button = lume::PointerButton::kLeft;
  event.x = x;
  event.y = y;
  return event;
}

// Records pointer downs that reach it during bubbling.
class RecordingParent : public lume::Widget {
 public:
  auto OnPointerEvent(const lume::PointerEvent& event) -> bool override {
    if (event.action == lume::PointerAction::kDown) {
      ++downs;
    }
    return false;
  }

  int downs = 0;
};

// Removes itself from its parent during its own pointer-down callback.
class SelfRemovingChild : public lume::Widget {
 public:
  auto OnPointerEvent(const lume::PointerEvent& event) -> bool override {
    if (event.action == lume::PointerAction::kDown && on_down) {
      on_down();
    }
    return false;
  }

  std::function<void()> on_down;
};

LUME_TEST(reparenting) {
  auto first = std::make_shared<lume::Column>();
  auto second = std::make_shared<lume::Column>();
  auto child = std::make_shared<lume::Widget>();

  first->AddChild(child);
  second->AddChild(child);

  LUME_CHECK(first->Children().empty());
  LUME_CHECK_EQ(second->Children().size(), std::size_t{1});
  LUME_CHECK(child->Parent() == second);
  LUME_CHECK(child->ParentRaw() == second.get());

  second->AddChild(child);
  LUME_CHECK_EQ(second->Children().size(), std::size_t{1});

  second->RemoveChild(child);
  LUME_CHECK(second->Children().empty());
  LUME_CHECK(child->Parent() == nullptr);
  LUME_CHECK(child->ParentRaw() == nullptr);
}

LUME_TEST(constructor_tree_adoption) {
  auto tree = std::make_shared<ConstructorTree>();
  // The child was added while the parent was still under construction, so the
  // weak back-pointer is empty until the first layout adopts the tree.
  LUME_CHECK(tree->Child()->Parent() == nullptr);

  tree->SetWidth(50.0F);
  tree->SetHeight(50.0F);
  tree->Child()->SetWidth(10.0F);
  tree->Child()->SetHeight(10.0F);
  tree->Layout(50.0F, 50.0F);
  LUME_CHECK(tree->Child()->Parent() == tree);
}

LUME_TEST(child_outlives_parent) {
  auto owner = std::make_shared<lume::Column>();
  auto survivor = std::make_shared<lume::Widget>();
  owner->AddChild(survivor);
  LUME_CHECK(survivor->ParentRaw() == owner.get());

  owner.reset();
  // The parent must clear the non-owning back-pointer and the cached layout
  // parent, or the surviving child would propagate into freed memory.
  LUME_CHECK(survivor->Parent() == nullptr);
  LUME_CHECK(survivor->ParentRaw() == nullptr);

  // A surviving child must also be safely reusable under a new parent.
  auto next = std::make_shared<lume::Column>();
  next->AddChild(survivor);
  survivor->SetWidth(10.0F);
  survivor->SetHeight(10.0F);
  next->Layout(10.0F, 10.0F);
  LUME_CHECK(survivor->Parent() == next);
  LUME_CHECK(survivor->ParentRaw() == next.get());
  LUME_CHECK_EQ(survivor->Bounds().Width(), 10.0F);
}

LUME_TEST(ancestor_cycle_rejected) {
  auto root = std::make_shared<lume::Column>();
  auto branch = std::make_shared<lume::Column>();
  auto leaf = std::make_shared<lume::Widget>();
  root->AddChild(branch);
  branch->AddChild(leaf);

  // Inserting any ancestor under a descendant would create an ownership cycle.
  leaf->AddChild(root);
  branch->AddChild(root);
  root->AddChild(root);
  LUME_CHECK(root->Parent() == nullptr);
  LUME_CHECK_EQ(root->Children().size(), std::size_t{1});
  LUME_CHECK_EQ(branch->Children().size(), std::size_t{1});
  LUME_CHECK(leaf->Children().empty());
  LUME_CHECK(leaf->Parent() == branch);
  LUME_CHECK(branch->Parent() == root);

  std::weak_ptr<lume::Widget> weak_first;
  {
    auto first = std::make_shared<lume::Column>();
    auto second = std::make_shared<lume::Widget>();
    first->AddChild(second);
    weak_first = first;
    // Rejected: if accepted, first and second would keep each other alive.
    second->AddChild(first);
    first.reset();
  }
  // Releasing the pair after the rejected insertion must free first.
  LUME_CHECK(weak_first.expired());
}

LUME_TEST(text_rejects_children_and_rolls_back) {
  auto owner = std::make_shared<lume::Column>();
  auto child = std::make_shared<lume::Widget>();
  owner->AddChild(child);

  // Text is a measured layout leaf. Adding a child must fail at the layout
  // layer and roll back, leaving the child under its original parent.
  auto text = std::make_shared<lume::Text>("label");
  text->AddChild(child);
  LUME_CHECK(text->Children().empty());
  LUME_CHECK(child->Parent() == owner);
  LUME_CHECK(child->ParentRaw() == owner.get());
  LUME_CHECK_EQ(owner->Children().size(), std::size_t{1});

  auto orphan = std::make_shared<lume::Widget>();
  text->AddChild(orphan);
  LUME_CHECK(text->Children().empty());
  LUME_CHECK(orphan->Parent() == nullptr);
  LUME_CHECK(orphan->ParentRaw() == nullptr);
}

LUME_TEST(mount_adopts_parent_links) {
  auto root = std::make_shared<ConstructorTree>();
  // Before mount, weak_from_this() was empty when the child was added.
  LUME_CHECK(root->Child()->Parent() == nullptr);

  lume::WidgetTree tree;
  tree.Mount(root);
  LUME_CHECK(root->Tree() == &tree);
  LUME_CHECK(root->Child()->Tree() == &tree);
  // Parent() is valid immediately after Mount, before the first layout.
  LUME_CHECK(root->Child()->Parent() == root);
  LUME_CHECK(root->Child()->ParentRaw() == root.get());

  tree.Unmount();
  LUME_CHECK(root->Tree() == nullptr);
  LUME_CHECK(root->Child()->Tree() == nullptr);
  // Unmount keeps structural parent links inside the detached subtree.
  LUME_CHECK(root->Child()->Parent() == root);
}

LUME_TEST(focus_and_subtree_cleanup) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(200.0F);
  root->SetHeight(200.0F);
  auto branch = std::make_shared<lume::Column>();
  branch->SetWidth(100.0F);
  branch->SetHeight(100.0F);
  auto leaf = std::make_shared<lume::Widget>();
  leaf->SetWidth(50.0F);
  leaf->SetHeight(50.0F);
  leaf->SetFocusable(true);
  branch->AddChild(leaf);
  root->AddChild(branch);

  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(200.0F, 200.0F);
  LUME_CHECK(tree.Focused() == nullptr);

  leaf->RequestFocus();
  LUME_CHECK(tree.Focused() == leaf);
  LUME_CHECK(tree.IsFocused(leaf.get()));

  // Hiding an ancestor clears descendant focus and requests a repaint.
  LUME_CHECK(BumpedBy([&branch] { branch->SetVisible(false); }));
  LUME_CHECK(tree.Focused() == nullptr);
  LUME_CHECK(!tree.IsFocused(leaf.get()));
  branch->SetVisible(true);
  leaf->RequestFocus();
  LUME_CHECK(tree.Focused() == leaf);

  // A child added after Mount is adopted immediately and cannot steal focus
  // when it is not focusable.
  auto other = std::make_shared<lume::Widget>();
  other->SetWidth(10.0F);
  other->SetHeight(10.0F);
  root->AddChild(other);
  LUME_CHECK(other->Tree() == &tree);
  LUME_CHECK(other->Parent() == root);
  other->RequestFocus();
  LUME_CHECK(tree.Focused() == leaf);

  // Removing the focused subtree clears focus and the tree association while
  // preserving parent links within the detached subtree.
  LUME_CHECK(BumpedBy([&root, &branch] { root->RemoveChild(branch); }));
  LUME_CHECK(tree.Focused() == nullptr);
  LUME_CHECK(branch->Tree() == nullptr);
  LUME_CHECK(leaf->Tree() == nullptr);
  LUME_CHECK(branch->Parent() == nullptr);
  LUME_CHECK(leaf->Parent() == branch);

  // Re-adding re-adopts the whole subtree, including descendants.
  root->AddChild(branch);
  LUME_CHECK(branch->Tree() == &tree);
  LUME_CHECK(leaf->Tree() == &tree);
  leaf->RequestFocus();
  LUME_CHECK(tree.Focused() == leaf);
}

LUME_TEST(pointer_lifecycle_cleanup) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(400.0F);
  root->SetHeight(300.0F);
  auto card = std::make_shared<lume::Widget>();
  card->SetWidth(200.0F);
  card->SetHeight(100.0F);
  auto child = std::make_shared<lume::Widget>();
  child->SetWidth(50.0F);
  child->SetHeight(30.0F);
  card->AddChild(child);
  root->AddChild(card);

  int clicks = 0;
  card->SetOnClick([&clicks] { ++clicks; });

  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(400.0F, 300.0F);

  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 20.0F, 20.0F)));
  LUME_CHECK(tree.ClickTarget() == card.get());
  LUME_CHECK(tree.PointerCapture() == child);

  // Hiding the click target mid-gesture aborts the gesture.
  card->SetVisible(false);
  LUME_CHECK(tree.ClickTarget() == nullptr);
  LUME_CHECK(tree.PointerCapture() == nullptr);
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 20.0F, 20.0F)));
  LUME_CHECK_EQ(clicks, 0);

  card->SetVisible(true);
  root->Layout(400.0F, 300.0F);
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 20.0F, 20.0F)));
  LUME_CHECK(tree.ClickTarget() == card.get());
  LUME_CHECK(tree.PointerCapture() == child);

  // Detaching the subtree mid-gesture also aborts it.
  root->RemoveChild(card);
  LUME_CHECK(tree.ClickTarget() == nullptr);
  LUME_CHECK(tree.PointerCapture() == nullptr);
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 20.0F, 20.0F)));
  LUME_CHECK_EQ(clicks, 0);
  LUME_CHECK(root->Children().empty());
}

LUME_TEST(unmount_cleanup_and_remount) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(200.0F);
  root->SetHeight(100.0F);
  auto widget = std::make_shared<lume::Widget>();
  widget->SetWidth(100.0F);
  widget->SetHeight(50.0F);
  widget->SetFocusable(true);
  root->AddChild(widget);

  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(200.0F, 100.0F);
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 10.0F, 10.0F)));
  LUME_CHECK(tree.PointerCapture() == widget);
  LUME_CHECK(tree.Focused() == widget);

  tree.Unmount();
  LUME_CHECK(!tree.IsMounted());
  LUME_CHECK(tree.Root() == nullptr);
  LUME_CHECK(tree.Focused() == nullptr);
  LUME_CHECK(tree.PointerCapture() == nullptr);
  LUME_CHECK(tree.ClickTarget() == nullptr);
  LUME_CHECK(root->Tree() == nullptr);
  LUME_CHECK(widget->Tree() == nullptr);
  LUME_CHECK(widget->Parent() == root);

  tree.Mount(root);
  LUME_CHECK(tree.IsMounted());
  LUME_CHECK(root->Tree() == &tree);
  LUME_CHECK(widget->Tree() == &tree);
  LUME_CHECK(widget->Parent() == root);
  LUME_CHECK(tree.Focused() == nullptr);
  LUME_CHECK(tree.PointerCapture() == nullptr);
}

LUME_TEST(per_tree_focus_isolation) {
  auto root_a = std::make_shared<lume::Widget>();
  auto first = std::make_shared<lume::Widget>();
  first->SetFocusable(true);
  root_a->AddChild(first);

  auto root_b = std::make_shared<lume::Widget>();
  auto second = std::make_shared<lume::Widget>();
  second->SetFocusable(true);
  root_b->AddChild(second);

  lume::WidgetTree tree_a;
  lume::WidgetTree tree_b;
  tree_a.Mount(root_a);
  tree_b.Mount(root_b);

  first->RequestFocus();
  second->RequestFocus();
  LUME_CHECK(tree_a.Focused() == first);
  LUME_CHECK(tree_b.Focused() == second);
  LUME_CHECK(first->Tree() == &tree_a);
  LUME_CHECK(second->Tree() == &tree_b);

  first->ReleaseFocus();
  LUME_CHECK(tree_a.Focused() == nullptr);
  LUME_CHECK(tree_b.Focused() == second);
  second->RequestFocus();
  LUME_CHECK(tree_b.Focused() == second);
  tree_b.ClearFocus();
  LUME_CHECK(tree_a.Focused() == nullptr);
  LUME_CHECK(tree_b.Focused() == nullptr);
}

LUME_TEST(static_compatibility_is_tree_aware) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(200.0F);
  root->SetHeight(100.0F);
  auto card = std::make_shared<lume::Widget>();
  card->SetWidth(100.0F);
  card->SetHeight(50.0F);
  card->SetFocusable(true);
  card->SetOnClick([] {});
  root->AddChild(card);

  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(200.0F, 100.0F);

  card->RequestFocus();
  LUME_CHECK(lume::Widget::IsFocused(card.get()));
  LUME_CHECK(lume::Widget::Focused() == card);
  LUME_CHECK(BumpedBy([] { lume::Widget::ClearFocus(); }));
  LUME_CHECK(tree.Focused() == nullptr);
  LUME_CHECK(lume::Widget::Focused() == nullptr);

  lume::Widget::SetClickTarget(card.get());
  LUME_CHECK(tree.ClickTarget() == card.get());
  LUME_CHECK(lume::Widget::ClickTarget() == card.get());
  lume::Widget::SetClickTarget(nullptr);
  LUME_CHECK(tree.ClickTarget() == nullptr);
  LUME_CHECK(lume::Widget::ClickTarget() == nullptr);

  // Unmounted widgets still use the process-wide detached fallback.
  auto detached = std::make_shared<lume::Widget>();
  detached->SetFocusable(true);
  LUME_CHECK(BumpedBy([&detached] { detached->RequestFocus(); }));
  LUME_CHECK(lume::Widget::Focused() == detached);
  LUME_CHECK(lume::Widget::IsFocused(detached.get()));
  LUME_CHECK(BumpedBy([] { lume::Widget::ClearFocus(); }));
  LUME_CHECK(lume::Widget::Focused() == nullptr);
}

LUME_TEST(cross_tree_reparent) {
  auto root_a = std::make_shared<lume::Column>();
  root_a->SetWidth(100.0F);
  root_a->SetHeight(100.0F);
  auto root_b = std::make_shared<lume::Column>();
  root_b->SetWidth(100.0F);
  root_b->SetHeight(100.0F);
  auto child = std::make_shared<lume::Widget>();
  child->SetWidth(20.0F);
  child->SetHeight(20.0F);
  child->SetFocusable(true);
  root_a->AddChild(child);

  lume::WidgetTree tree_a;
  lume::WidgetTree tree_b;
  tree_a.Mount(root_a);
  tree_b.Mount(root_b);
  root_a->Layout(100.0F, 100.0F);
  root_b->Layout(100.0F, 100.0F);

  child->RequestFocus();
  LUME_CHECK(tree_a.Focused() == child);

  // Moving a focused child to another tree detaches it from the old tree.
  root_b->AddChild(child);
  LUME_CHECK(root_a->Children().empty());
  LUME_CHECK_EQ(root_b->Children().size(), std::size_t{1});
  LUME_CHECK(child->Parent() == root_b);
  LUME_CHECK(child->Tree() == &tree_b);
  LUME_CHECK(tree_a.Focused() == nullptr);
  LUME_CHECK(tree_b.Focused() == nullptr);
  child->RequestFocus();
  LUME_CHECK(tree_b.Focused() == child);
  LUME_CHECK(tree_a.Focused() == nullptr);
}

LUME_TEST(click_callback_removal_in_tree) {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(400.0F);
  root->SetHeight(300.0F);
  auto card = std::make_shared<lume::Widget>();
  card->SetWidth(200.0F);
  card->SetHeight(100.0F);
  auto child = std::make_shared<lume::Widget>();
  child->SetWidth(50.0F);
  child->SetHeight(30.0F);
  card->AddChild(child);
  root->AddChild(card);

  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(400.0F, 300.0F);

  const std::weak_ptr<lume::Widget> weak_card = card;
  int clicks = 0;
  card->SetOnClick([&clicks, &root, &card] {
    ++clicks;
    root->RemoveChild(card);
    card.reset();
  });

  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 20.0F, 20.0F)));
  LUME_CHECK(tree.ClickTarget() == card.get());
  LUME_CHECK(tree.PointerCapture() == child);
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 20.0F, 20.0F)));
  // The click callback removed the subtree mid-gesture; the dispatch chain
  // kept the widgets alive until the event finished.
  LUME_CHECK_EQ(clicks, 1);
  LUME_CHECK(card == nullptr);
  LUME_CHECK(weak_card.expired());
  LUME_CHECK(root->Children().empty());
  LUME_CHECK(tree.PointerCapture() == nullptr);
  LUME_CHECK(tree.ClickTarget() == nullptr);
}

LUME_TEST(pinned_bubble_survives_removal) {
  auto parent = std::make_shared<RecordingParent>();
  parent->SetWidth(200.0F);
  parent->SetHeight(100.0F);
  auto child = std::make_shared<SelfRemovingChild>();
  child->SetWidth(50.0F);
  child->SetHeight(30.0F);
  parent->AddChild(child);

  lume::WidgetTree tree;
  tree.Mount(parent);
  parent->Layout(200.0F, 100.0F);

  const std::weak_ptr<SelfRemovingChild> weak_child = child;
  child->on_down = [&parent, &child] {
    parent->RemoveChild(child);
    child.reset();
  };

  // The child removes itself while handling the down event. The ancestor
  // chain was pinned before callbacks ran, so the parent still receives it.
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 10.0F, 10.0F));
  LUME_CHECK_EQ(parent->downs, 1);
  LUME_CHECK(child == nullptr);
  LUME_CHECK(weak_child.expired());
  LUME_CHECK(parent->Children().empty());
  LUME_CHECK(tree.PointerCapture() == nullptr);
  LUME_CHECK(tree.ClickTarget() == nullptr);
}

LUME_TEST(deep_chain_pins_ancestors_beyond_inline_capacity) {
  constexpr std::size_t kDepth = 24;
  auto root = std::make_shared<RecordingParent>();
  root->SetWidth(300.0F);
  root->SetHeight(300.0F);
  std::vector<std::shared_ptr<RecordingParent>> ancestors;
  ancestors.push_back(root);
  std::shared_ptr<lume::Widget> parent = root;
  for (std::size_t depth = 0; depth < kDepth; ++depth) {
    auto node = std::make_shared<RecordingParent>();
    node->SetWidth(300.0F);
    node->SetHeight(300.0F);
    parent->AddChild(node);
    ancestors.push_back(node);
    parent = node;
  }
  auto child = std::make_shared<SelfRemovingChild>();
  child->SetWidth(300.0F);
  child->SetHeight(300.0F);
  parent->AddChild(child);

  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(300.0F, 300.0F);

  const std::weak_ptr<SelfRemovingChild> weak_child = child;
  child->on_down = [&parent, &child] {
    parent->RemoveChild(child);
    child.reset();
  };

  // The chain is deeper than the inline buffer, so the vector fallback pins
  // every ancestor. Removing the child mid-dispatch must not drop bubbles.
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 10.0F, 10.0F));
  LUME_CHECK(child == nullptr);
  LUME_CHECK(weak_child.expired());
  LUME_CHECK(parent->Children().empty());
  LUME_CHECK(tree.PointerCapture() == nullptr);
  LUME_CHECK(tree.ClickTarget() == nullptr);
  for (const auto& ancestor : ancestors) {
    LUME_CHECK_EQ(ancestor->downs, 1);
  }
}

LUME_TEST(deep_chain_click_target_is_nearest_ancestor) {
  constexpr std::size_t kDepth = 20;
  constexpr std::size_t kInnerIndex = 12;
  auto root = std::make_shared<lume::Widget>();
  root->SetWidth(300.0F);
  root->SetHeight(300.0F);
  int root_clicks = 0;
  int inner_clicks = 0;
  root->SetOnClick([&root_clicks] { ++root_clicks; });
  std::vector<std::shared_ptr<lume::Widget>> chain;
  chain.push_back(root);
  for (std::size_t depth = 0; depth < kDepth; ++depth) {
    auto node = std::make_shared<lume::Widget>();
    node->SetWidth(300.0F);
    node->SetHeight(300.0F);
    chain.back()->AddChild(node);
    chain.push_back(node);
  }
  auto leaf = std::make_shared<lume::Widget>();
  leaf->SetWidth(300.0F);
  leaf->SetHeight(300.0F);
  chain.back()->AddChild(leaf);
  chain.push_back(leaf);

  // The nearest click target sits deep inside the overflow part of the chain;
  // the root callback must not win.
  chain.at(kInnerIndex)->SetOnClick([&inner_clicks] { ++inner_clicks; });

  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(300.0F, 300.0F);

  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 10.0F, 10.0F)));
  LUME_CHECK(tree.ClickTarget() == chain.at(kInnerIndex).get());
  LUME_CHECK(tree.PointerCapture() == leaf);
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 10.0F, 10.0F)));
  LUME_CHECK_EQ(inner_clicks, 1);
  LUME_CHECK_EQ(root_clicks, 0);
  LUME_CHECK(tree.ClickTarget() == nullptr);
  LUME_CHECK(tree.PointerCapture() == nullptr);
}

LUME_TEST(clip_to_bounds_is_paint_only_and_idempotent) {
  auto widget = std::make_shared<lume::Widget>();
  widget->SetWidth(80.0F);
  widget->SetHeight(40.0F);
  widget->Layout(80.0F, 40.0F);
  LUME_CHECK(!widget->ClipToBounds());

  // Enabling clipping changes only the command stream, so it bumps the scene
  // generation and setting the same value again is a no-op.
  LUME_CHECK(BumpedBy([&widget] { widget->SetClipToBounds(true); }));
  LUME_CHECK(widget->ClipToBounds());
  LUME_CHECK(!BumpedBy([&widget] { widget->SetClipToBounds(true); }));
  LUME_CHECK(BumpedBy([&widget] { widget->SetClipToBounds(false); }));
  LUME_CHECK(!widget->ClipToBounds());

  // The base Options builder applies the same option; a factory that ignores
  // it leaves the concrete widget default intact.
  auto built =
      lume::Widget::Options().WithWidth(80.0F).WithHeight(40.0F).WithClipToBounds(true).Build();
  LUME_CHECK(built->ClipToBounds());
  auto plain_button = lume::Button::Build(lume::Widget::Options().WithClipToBounds(false));
  LUME_CHECK(!plain_button->ClipToBounds());
  auto default_button = lume::Button::Build();
  LUME_CHECK(default_button->ClipToBounds());
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
