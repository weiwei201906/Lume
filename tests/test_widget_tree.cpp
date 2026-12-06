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

}  // namespace

auto main() -> int {
  if (!TestReparenting() || !TestConstructorTreeAdoption() || !TestChildOutlivesParent()) {
    return 1;
  }

  std::println("test_widget_tree: ok");
  return 0;
}
