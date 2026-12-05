import std;
import lume;

namespace {

auto TestBasicLayout() -> bool {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(400.0F);
  root->SetHeight(300.0F);
  root->SetPadding(10.0F);
  root->SetAlignItems(lume::AlignItems::kStart);

  auto child = std::make_shared<lume::Widget>();
  child->SetWidth(100.0F);
  child->SetHeight(50.0F);
  root->AddChild(child);

  root->Layout(400.0F, 300.0F);

  const lume::Rect& bounds = child->Bounds();
  if (bounds.left != 10.0F || bounds.top != 10.0F) {
    std::println("unexpected child origin: {} {}", bounds.left, bounds.top);
    return false;
  }
  if (bounds.Width() != 100.0F || bounds.Height() != 50.0F) {
    std::println("unexpected child size: {} {}", bounds.Width(), bounds.Height());
    return false;
  }

  child->SetWidth(80.0F);
  root->Layout(400.0F, 300.0F);
  return child->Bounds().Width() == 80.0F;
}

auto TestNestedDirtyPropagation() -> bool {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(400.0F);
  root->SetHeight(300.0F);
  root->SetAlignItems(lume::AlignItems::kStart);

  auto middle = std::make_shared<lume::Column>();
  auto leaf = std::make_shared<lume::Widget>();
  leaf->SetWidth(40.0F);
  leaf->SetHeight(20.0F);
  middle->AddChild(leaf);
  root->AddChild(middle);

  root->Layout(400.0F, 300.0F);
  if (leaf->Bounds().Width() != 40.0F) {
    return false;
  }

  // An idle layout after the first pass must still see changes made deep in
  // the tree: the dirty flag has to propagate through every ancestor.
  leaf->SetWidth(70.0F);
  root->Layout(400.0F, 300.0F);
  return leaf->Bounds().Width() == 70.0F;
}

}  // namespace

auto main() -> int {
  if (!TestBasicLayout() || !TestNestedDirtyPropagation()) {
    return 1;
  }

  std::println("test_layout: ok");
  return 0;
}
