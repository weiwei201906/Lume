import std;
import lume;

auto main() -> int {
  auto root = std::make_shared<lume::Row>();
  root->SetWidth(300.0F);
  root->SetHeight(100.0F);

  auto left = std::make_shared<lume::Widget>();
  left->SetWidth(50.0F);
  left->SetHeight(50.0F);

  auto spacer = std::make_shared<lume::Spacer>();

  auto right = std::make_shared<lume::Widget>();
  right->SetWidth(50.0F);
  right->SetHeight(50.0F);

  root->AddChild(left);
  root->AddChild(spacer);
  root->AddChild(right);
  root->Layout(300.0F, 100.0F);

  if (spacer->Bounds().Width() <= 0.0F) {
    return 1;
  }
  if (right->Bounds().left < 240.0F) {
    return 1;
  }

  right->SetVisible(false);
  root->Layout(300.0F, 100.0F);
  if (right->Bounds().Width() > 0.5F) {
    return 1;
  }

  std::println("test_flex: ok");
  return 0;
}
