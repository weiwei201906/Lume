import std;
import lume;

namespace {

auto MakeEvent(lume::PointerAction action, float x, float y) -> lume::PointerEvent {
  lume::PointerEvent event;
  event.action = action;
  event.button = lume::PointerButton::kLeft;
  event.x = x;
  event.y = y;
  return event;
}

}  // namespace

auto main() -> int {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(400.0F);
  root->SetHeight(300.0F);

  auto detector = std::make_shared<lume::GestureDetector>();
  detector->SetWidth(200.0F);
  detector->SetHeight(100.0F);

  auto child = std::make_shared<lume::Widget>();
  child->SetWidth(200.0F);
  child->SetHeight(100.0F);
  detector->SetChild(child);
  root->AddChild(detector);

  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(400.0F, 300.0F);

  int taps = 0;
  int drag_starts = 0;
  int drag_updates = 0;
  int drag_ends = 0;
  float total_dx = 0.0F;
  detector->SetOnTap([&taps] { ++taps; });
  detector->SetOnDragStart([&drag_starts] { ++drag_starts; });
  detector->SetOnDragUpdate([&drag_updates, &total_dx](float dx, float) {
    ++drag_updates;
    total_dx += dx;
  });
  detector->SetOnDragEnd([&drag_ends] { ++drag_ends; });

  (void)tree.DispatchPointer(MakeEvent(lume::PointerAction::kDown, 20.0F, 20.0F));
  (void)tree.DispatchPointer(MakeEvent(lume::PointerAction::kMove, 40.0F, 20.0F));
  (void)tree.DispatchPointer(MakeEvent(lume::PointerAction::kMove, 70.0F, 20.0F));
  if (!tree.DispatchPointer(MakeEvent(lume::PointerAction::kUp, 70.0F, 20.0F))) {
    return 1;
  }

  if (taps != 0 || drag_starts != 1 || drag_updates != 2 || drag_ends != 1) {
    return 1;
  }
  if (total_dx != 50.0F) {
    return 1;
  }
  if (tree.PointerCapture() != nullptr) {
    return 1;
  }

  (void)tree.DispatchPointer(MakeEvent(lume::PointerAction::kDown, 20.0F, 20.0F));
  if (!tree.DispatchPointer(MakeEvent(lume::PointerAction::kUp, 20.0F, 20.0F))) {
    return 1;
  }
  if (taps != 1) {
    return 1;
  }

  std::println("test_gesture: ok");
  return 0;
}
