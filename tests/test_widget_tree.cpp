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

auto TestReparenting() -> bool {
  auto first = std::make_shared<lume::Column>();
  auto second = std::make_shared<lume::Column>();
  auto child = std::make_shared<lume::Widget>();

  first->AddChild(child);
  second->AddChild(child);

  if (!first->Children().empty() || second->Children().size() != 1) {
    return false;
  }
  if (child->Parent() != second || child->ParentRaw() != second.get()) {
    return false;
  }

  second->AddChild(child);
  if (second->Children().size() != 1) {
    return false;
  }

  second->RemoveChild(child);
  return second->Children().empty() && child->Parent() == nullptr && child->ParentRaw() == nullptr;
}

auto TestConstructorTreeAdoption() -> bool {
  auto tree = std::make_shared<ConstructorTree>();
  // The child was added while the parent was still under construction, so the
  // weak back-pointer is empty until the first layout adopts the tree.
  if (tree->Child()->Parent() != nullptr) {
    return false;
  }

  tree->SetWidth(50.0F);
  tree->SetHeight(50.0F);
  tree->Child()->SetWidth(10.0F);
  tree->Child()->SetHeight(10.0F);
  tree->Layout(50.0F, 50.0F);
  return tree->Child()->Parent() == tree;
}

auto TestChildOutlivesParent() -> bool {
  auto owner = std::make_shared<lume::Column>();
  auto survivor = std::make_shared<lume::Widget>();
  owner->AddChild(survivor);
  if (survivor->ParentRaw() != owner.get()) {
    return false;
  }

  owner.reset();
  // The parent must clear the non-owning back-pointer and the cached layout
  // parent, or the surviving child would propagate into freed memory.
  if (survivor->Parent() != nullptr || survivor->ParentRaw() != nullptr) {
    return false;
  }

  // A surviving child must also be safely reusable under a new parent.
  auto next = std::make_shared<lume::Column>();
  next->AddChild(survivor);
  survivor->SetWidth(10.0F);
  survivor->SetHeight(10.0F);
  next->Layout(10.0F, 10.0F);
  return survivor->Parent() == next && survivor->ParentRaw() == next.get() &&
         survivor->Bounds().Width() == 10.0F;
}

auto TestAncestorCycleRejected() -> bool {
  auto root = std::make_shared<lume::Column>();
  auto branch = std::make_shared<lume::Column>();
  auto leaf = std::make_shared<lume::Widget>();
  root->AddChild(branch);
  branch->AddChild(leaf);

  // Inserting any ancestor under a descendant would create an ownership cycle.
  leaf->AddChild(root);
  branch->AddChild(root);
  root->AddChild(root);
  if (root->Parent() != nullptr || root->Children().size() != 1 || branch->Children().size() != 1 ||
      !leaf->Children().empty()) {
    return false;
  }
  if (leaf->Parent() != branch || branch->Parent() != root) {
    return false;
  }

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
  return weak_first.expired();
}

auto TestTextRejectsChildrenAndRollsBack() -> bool {
  auto owner = std::make_shared<lume::Column>();
  auto child = std::make_shared<lume::Widget>();
  owner->AddChild(child);

  // Text is a measured layout leaf. Adding a child must fail at the layout
  // layer and roll back, leaving the child under its original parent.
  auto text = std::make_shared<lume::Text>("label");
  text->AddChild(child);
  if (!text->Children().empty()) {
    return false;
  }
  if (child->Parent() != owner || child->ParentRaw() != owner.get() ||
      owner->Children().size() != 1) {
    return false;
  }

  auto orphan = std::make_shared<lume::Widget>();
  text->AddChild(orphan);
  return text->Children().empty() && orphan->Parent() == nullptr && orphan->ParentRaw() == nullptr;
}

auto TestMountAdoptsParentLinks() -> bool {
  auto root = std::make_shared<ConstructorTree>();
  // Before mount, weak_from_this() was empty when the child was added.
  if (root->Child()->Parent() != nullptr) {
    return false;
  }

  lume::WidgetTree tree;
  tree.Mount(root);
  if (root->Tree() != &tree || root->Child()->Tree() != &tree) {
    return false;
  }
  // Parent() is valid immediately after Mount, before the first layout.
  if (root->Child()->Parent() != root || root->Child()->ParentRaw() != root.get()) {
    return false;
  }

  tree.Unmount();
  if (root->Tree() != nullptr || root->Child()->Tree() != nullptr) {
    return false;
  }
  // Unmount keeps structural parent links inside the detached subtree.
  return root->Child()->Parent() == root;
}

auto TestFocusAndSubtreeCleanup() -> bool {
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
  if (tree.Focused() != nullptr) {
    return false;
  }

  leaf->RequestFocus();
  if (tree.Focused() != leaf || !tree.IsFocused(leaf.get())) {
    return false;
  }

  // Hiding an ancestor clears descendant focus and requests a repaint.
  if (!BumpedBy([&branch] { branch->SetVisible(false); })) {
    return false;
  }
  if (tree.Focused() != nullptr || tree.IsFocused(leaf.get())) {
    return false;
  }
  branch->SetVisible(true);
  leaf->RequestFocus();
  if (tree.Focused() != leaf) {
    return false;
  }

  // A child added after Mount is adopted immediately and cannot steal focus
  // when it is not focusable.
  auto other = std::make_shared<lume::Widget>();
  other->SetWidth(10.0F);
  other->SetHeight(10.0F);
  root->AddChild(other);
  if (other->Tree() != &tree || other->Parent() != root) {
    return false;
  }
  other->RequestFocus();
  if (tree.Focused() != leaf) {
    return false;
  }

  // Removing the focused subtree clears focus and the tree association while
  // preserving parent links within the detached subtree.
  if (!BumpedBy([&root, &branch] { root->RemoveChild(branch); })) {
    return false;
  }
  if (tree.Focused() != nullptr || branch->Tree() != nullptr || leaf->Tree() != nullptr) {
    return false;
  }
  if (branch->Parent() != nullptr || leaf->Parent() != branch) {
    return false;
  }

  // Re-adding re-adopts the whole subtree, including descendants.
  root->AddChild(branch);
  if (branch->Tree() != &tree || leaf->Tree() != &tree) {
    return false;
  }
  leaf->RequestFocus();
  return tree.Focused() == leaf;
}

auto TestPointerLifecycleCleanup() -> bool {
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

  if (tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 20.0F, 20.0F))) {
    return false;
  }
  if (tree.ClickTarget() != card.get() || tree.PointerCapture() != child) {
    return false;
  }

  // Hiding the click target mid-gesture aborts the gesture.
  card->SetVisible(false);
  if (tree.ClickTarget() != nullptr || tree.PointerCapture() != nullptr) {
    return false;
  }
  if (tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 20.0F, 20.0F))) {
    return false;
  }
  if (clicks != 0) {
    return false;
  }

  card->SetVisible(true);
  root->Layout(400.0F, 300.0F);
  if (tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 20.0F, 20.0F))) {
    return false;
  }
  if (tree.ClickTarget() != card.get() || tree.PointerCapture() != child) {
    return false;
  }

  // Detaching the subtree mid-gesture also aborts it.
  root->RemoveChild(card);
  if (tree.ClickTarget() != nullptr || tree.PointerCapture() != nullptr) {
    return false;
  }
  if (tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 20.0F, 20.0F))) {
    return false;
  }
  return clicks == 0 && root->Children().empty();
}

auto TestUnmountCleanupAndRemount() -> bool {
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
  if (tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 10.0F, 10.0F))) {
    return false;
  }
  if (tree.PointerCapture() != widget || tree.Focused() != widget) {
    return false;
  }

  tree.Unmount();
  if (tree.IsMounted() || tree.Root() != nullptr || tree.Focused() != nullptr ||
      tree.PointerCapture() != nullptr || tree.ClickTarget() != nullptr) {
    return false;
  }
  if (root->Tree() != nullptr || widget->Tree() != nullptr) {
    return false;
  }
  if (widget->Parent() != root) {
    return false;
  }

  tree.Mount(root);
  if (!tree.IsMounted() || root->Tree() != &tree || widget->Tree() != &tree) {
    return false;
  }
  return widget->Parent() == root && tree.Focused() == nullptr && tree.PointerCapture() == nullptr;
}

auto TestPerTreeFocusIsolation() -> bool {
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
  if (tree_a.Focused() != first || tree_b.Focused() != second) {
    return false;
  }
  if (first->Tree() != &tree_a || second->Tree() != &tree_b) {
    return false;
  }

  first->ReleaseFocus();
  if (tree_a.Focused() != nullptr || tree_b.Focused() != second) {
    return false;
  }
  second->RequestFocus();
  if (tree_b.Focused() != second) {
    return false;
  }
  tree_b.ClearFocus();
  return tree_a.Focused() == nullptr && tree_b.Focused() == nullptr;
}

auto TestStaticCompatibilityIsTreeAware() -> bool {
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
  if (!lume::Widget::IsFocused(card.get()) || lume::Widget::Focused() != card) {
    return false;
  }
  if (!BumpedBy([] { lume::Widget::ClearFocus(); })) {
    return false;
  }
  if (tree.Focused() != nullptr || lume::Widget::Focused() != nullptr) {
    return false;
  }

  lume::Widget::SetClickTarget(card.get());
  if (tree.ClickTarget() != card.get() || lume::Widget::ClickTarget() != card.get()) {
    return false;
  }
  lume::Widget::SetClickTarget(nullptr);
  if (tree.ClickTarget() != nullptr || lume::Widget::ClickTarget() != nullptr) {
    return false;
  }

  // Unmounted widgets still use the process-wide detached fallback.
  auto detached = std::make_shared<lume::Widget>();
  detached->SetFocusable(true);
  if (!BumpedBy([&detached] { detached->RequestFocus(); })) {
    return false;
  }
  if (lume::Widget::Focused() != detached || !lume::Widget::IsFocused(detached.get())) {
    return false;
  }
  if (!BumpedBy([] { lume::Widget::ClearFocus(); })) {
    return false;
  }
  return lume::Widget::Focused() == nullptr;
}

auto TestCrossTreeReparent() -> bool {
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
  if (tree_a.Focused() != child) {
    return false;
  }

  // Moving a focused child to another tree detaches it from the old tree.
  root_b->AddChild(child);
  if (!root_a->Children().empty() || root_b->Children().size() != 1) {
    return false;
  }
  if (child->Parent() != root_b || child->Tree() != &tree_b) {
    return false;
  }
  if (tree_a.Focused() != nullptr || tree_b.Focused() != nullptr) {
    return false;
  }
  child->RequestFocus();
  return tree_b.Focused() == child && tree_a.Focused() == nullptr;
}

auto TestClickCallbackRemovalInTree() -> bool {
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

  if (tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 20.0F, 20.0F))) {
    return false;
  }
  if (tree.ClickTarget() != card.get() || tree.PointerCapture() != child) {
    return false;
  }
  if (!tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 20.0F, 20.0F))) {
    return false;
  }
  // The click callback removed the subtree mid-gesture; the dispatch chain
  // kept the widgets alive until the event finished.
  return clicks == 1 && card == nullptr && weak_card.expired() && root->Children().empty() &&
         tree.PointerCapture() == nullptr && tree.ClickTarget() == nullptr;
}

auto TestPinnedBubbleSurvivesRemoval() -> bool {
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
  if (parent->downs != 1) {
    return false;
  }
  return child == nullptr && weak_child.expired() && parent->Children().empty() &&
         tree.PointerCapture() == nullptr && tree.ClickTarget() == nullptr;
}

}  // namespace

auto main() -> int {
  const bool ok = TestReparenting() && TestConstructorTreeAdoption() && TestChildOutlivesParent() &&
                  TestAncestorCycleRejected() && TestTextRejectsChildrenAndRollsBack() &&
                  TestMountAdoptsParentLinks() && TestFocusAndSubtreeCleanup() &&
                  TestPointerLifecycleCleanup() && TestUnmountCleanupAndRemount() &&
                  TestPerTreeFocusIsolation() && TestStaticCompatibilityIsTreeAware() &&
                  TestCrossTreeReparent() && TestClickCallbackRemovalInTree() &&
                  TestPinnedBubbleSurvivesRemoval();
  if (!ok) {
    return 1;
  }

  std::println("test_widget_tree: ok");
  return 0;
}
