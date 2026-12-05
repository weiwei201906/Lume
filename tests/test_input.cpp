import std;
import lume;

namespace {

auto Dispatch(lume::Widget& root, const lume::PointerEvent& pointer) -> bool {
  for (auto target = root.HitTest({pointer.x, pointer.y}); target != nullptr;
       target = target->Parent()) {
    if (target->OnPointerEvent(pointer)) {
      return true;
    }
  }
  return false;
}

}  // namespace

auto main() -> int {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(400.0F);
  root->SetHeight(300.0F);
  root->SetPadding(10.0F);
  root->SetAlignItems(lume::AlignItems::kStart);

  auto card = std::make_shared<lume::Widget>();
  card->SetWidth(200.0F);
  card->SetHeight(100.0F);
  card->SetBackground(lume::Color::FromRgba8(30, 30, 30));

  auto child = std::make_shared<lume::Widget>();
  child->SetWidth(50.0F);
  child->SetHeight(30.0F);
  card->AddChild(child);
  root->AddChild(card);

  int clicks = 0;
  card->SetOnClick([&clicks] { ++clicks; });

  root->Layout(400.0F, 300.0F);

  const auto target = root->HitTest({20.0F, 20.0F});
  if (target == nullptr || target->Bounds().Width() != 50.0F) {
    return 1;
  }

  lume::PointerEvent down;
  down.action = lume::PointerAction::kDown;
  down.button = lume::PointerButton::kLeft;
  down.x = 20.0F;
  down.y = 20.0F;
  lume::Widget::SetClickTarget(card.get());
  if (Dispatch(*root, down)) {
    return 1;
  }

  lume::PointerEvent up = down;
  up.action = lume::PointerAction::kUp;
  if (!Dispatch(*root, up)) {
    return 1;
  }
  if (clicks != 1) {
    return 1;
  }
  lume::Widget::SetClickTarget(nullptr);

  std::println("test_input: ok");
  return 0;
}
