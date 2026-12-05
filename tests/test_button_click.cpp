import std;
import lume;

namespace {

auto Dispatch(lume::Widget& root, std::shared_ptr<lume::Widget>& captured,
              const lume::PointerEvent& pointer) -> void {
  if (pointer.action == lume::PointerAction::kDown) {
    captured = root.HitTest({pointer.x, pointer.y});
    lume::Widget* click_target = nullptr;
    for (auto widget = captured; widget != nullptr; widget = widget->Parent()) {
      if (widget->HasOnClick()) {
        click_target = widget.get();
        break;
      }
    }
    lume::Widget::SetClickTarget(click_target);
  }
  if (captured == nullptr) {
    return;
  }
  for (auto target = captured; target != nullptr; target = target->Parent()) {
    if (target->OnPointerEvent(pointer)) {
      break;
    }
  }
  if (pointer.action == lume::PointerAction::kUp) {
    lume::Widget::SetClickTarget(nullptr);
    captured.reset();
  }
}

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
  root->SetWidth(1280.0F);
  root->SetHeight(720.0F);
  root->SetPadding(36.0F);
  root->SetAlignItems(lume::AlignItems::kStretch);

  auto title = std::make_shared<lume::Text>("Lume", 52.0F);
  root->AddChild(title);

  auto row = std::make_shared<lume::Row>();
  row->SetFlexGrow(1.0F);
  root->AddChild(row);

  auto button = std::make_shared<lume::Button>("Click");
  int clicks = 0;
  button->SetOnClick([&clicks] { ++clicks; });
  root->AddChild(button);

  int root_clicks = 0;
  root->SetOnClick([&root_clicks] { ++root_clicks; });

  root->Layout(1280.0F, 720.0F);

  const lume::Rect& bounds = button->Bounds();
  if (bounds.Width() <= 0.0F || bounds.Height() <= 0.0F) {
    std::println("button has no area: {}x{}", bounds.Width(), bounds.Height());
    return 1;
  }

  const lume::Point center{
      bounds.left + (bounds.Width() * 0.5F),
      bounds.top + (bounds.Height() * 0.5F),
  };
  std::shared_ptr<lume::Widget> captured;
  Dispatch(*root, captured, MakeEvent(lume::PointerAction::kDown, center.x, center.y));
  Dispatch(*root, captured, MakeEvent(lume::PointerAction::kUp, center.x, center.y));

  if (clicks != 1) {
    std::println("button click count: {}", clicks);
    return 1;
  }
  if (root_clicks != 0) {
    std::println("parent click count: {}", root_clicks);
    return 1;
  }

  std::println("test_button_click: ok");
  return 0;
}
