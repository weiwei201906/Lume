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

}  // namespace

auto main() -> int {
  const bool ok = TestReparenting() && TestConstructorTreeAdoption() && TestChildOutlivesParent() &&
                  TestAncestorCycleRejected() && TestTextRejectsChildrenAndRollsBack();
  if (!ok) {
    return 1;
  }

  std::println("test_widget_tree: ok");
  return 0;
}
