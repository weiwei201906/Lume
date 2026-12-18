// Pointer routing through WidgetTree: hit testing, click bubbling, pointer
// capture, release-outside cancellation, and focus requests.
import std;
import lume;

namespace {

auto MakePointer(lume::PointerAction action, float x, float y) -> lume::PointerEvent {
  lume::PointerEvent event;
  event.action = action;
  event.button = lume::PointerButton::kLeft;
  event.x = x;
  event.y = y;
  return event;
}

auto TestClickBubblingAndCapture() -> bool {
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
  int root_clicks = 0;
  card->SetOnClick([&clicks] { ++clicks; });
  root->SetOnClick([&root_clicks] { ++root_clicks; });

  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(400.0F, 300.0F);

  const auto target = root->HitTest({20.0F, 20.0F});
  if (target == nullptr || target->Bounds().Width() != 50.0F) {
    return false;
  }

  // Down hits the child, bubbles to the card, and returns false because no
  // widget consumed the press. The card becomes the click target.
  if (tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 20.0F, 20.0F))) {
    return false;
  }
  if (tree.PointerCapture() != child || tree.ClickTarget() != card.get()) {
    return false;
  }
  if (!tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 20.0F, 20.0F))) {
    return false;
  }
  if (clicks != 1 || root_clicks != 0) {
    return false;
  }
  if (tree.PointerCapture() != nullptr || tree.ClickTarget() != nullptr) {
    return false;
  }

  // Down on the child, move and up outside the card: capture keeps the child
  // and card in the bubble chain, but neither is inside the release point, so
  // the click is cancelled and the root must not treat it as its own click.
  if (tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 20.0F, 20.0F))) {
    return false;
  }
  if (tree.PointerCapture() != child) {
    return false;
  }
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 300.0F, 250.0F));
  if (tree.PointerCapture() != child) {
    return false;
  }
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 300.0F, 250.0F));
  if (clicks != 1 || root_clicks != 0) {
    return false;
  }
  if (tree.PointerCapture() != nullptr || tree.ClickTarget() != nullptr) {
    return false;
  }

  // A click outside the card hits the root itself and fires the root callback.
  if (tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 300.0F, 250.0F))) {
    return false;
  }
  if (!tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 300.0F, 250.0F))) {
    return false;
  }
  return clicks == 1 && root_clicks == 1;
}

auto TestFocusRouting() -> bool {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(200.0F);
  root->SetHeight(100.0F);
  auto focusable = std::make_shared<lume::Widget>();
  focusable->SetWidth(50.0F);
  focusable->SetHeight(50.0F);
  focusable->SetFocusable(true);
  root->AddChild(focusable);

  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(200.0F, 100.0F);

  if (tree.Focused() != nullptr) {
    return false;
  }
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 10.0F, 10.0F));
  if (tree.Focused() != focusable || !tree.IsFocused(focusable.get())) {
    return false;
  }
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 10.0F, 10.0F));

  // Clicking a non-focusable ancestor leaves focus where it is.
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, 150.0F, 80.0F));
  (void)tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, 150.0F, 80.0F));
  if (tree.Focused() != focusable) {
    return false;
  }

  focusable->SetFocusable(false);
  return tree.Focused() == nullptr && !tree.IsFocused(focusable.get());
}

}  // namespace

auto main() -> int {
  if (!TestClickBubblingAndCapture() || !TestFocusRouting()) {
    return 1;
  }

  std::println("test_input: ok");
  return 0;
}
