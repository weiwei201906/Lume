import std;
import lume;

auto main() -> int {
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
    return 1;
  }
  if (bounds.Width() != 100.0F || bounds.Height() != 50.0F) {
    std::println("unexpected child size: {} {}", bounds.Width(), bounds.Height());
    return 1;
  }

  child->SetWidth(80.0F);
  root->Layout(400.0F, 300.0F);
  if (child->Bounds().Width() != 80.0F) {
    return 1;
  }

  std::println("test_layout: ok");
  return 0;
}
