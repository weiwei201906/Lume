// Callback safety: widget, text field, and gesture callbacks are snapshotted
// before invocation, and the owning object is pinned so a callback may replace
// itself, remove the widget from the tree, or drop the last external reference.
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

auto MakeChar(char32_t character) -> lume::KeyEvent {
  lume::KeyEvent event;
  event.action = lume::KeyAction::kChar;
  event.character = character;
  return event;
}

auto MakeKey(lume::KeyCode code) -> lume::KeyEvent {
  lume::KeyEvent event;
  event.action = lume::KeyAction::kDown;
  event.code = code;
  return event;
}

auto MakeRoot() -> std::shared_ptr<lume::Column> {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(400.0F);
  root->SetHeight(300.0F);
  return root;
}

auto TestWidgetClickCallbackReplacement() -> bool {
  auto root = MakeRoot();
  auto card = std::make_shared<lume::Widget>();
  card->SetWidth(100.0F);
  card->SetHeight(50.0F);
  root->AddChild(card);
  root->Layout(400.0F, 300.0F);

  int first = 0;
  int second = 0;
  card->SetOnClick([&first, &second, &card] {
    ++first;
    // Replace on_click_ while the old callback is still running.
    card->SetOnClick([&second] { ++second; });
  });

  lume::Widget::SetClickTarget(card.get());
  const auto down = MakePointer(lume::PointerAction::kDown, 10.0F, 10.0F);
  const auto up = MakePointer(lume::PointerAction::kUp, 10.0F, 10.0F);
  if (card->OnPointerEvent(down) || !card->OnPointerEvent(up)) {
    return false;
  }
  if (first != 1 || second != 0) {
    return false;
  }
  if (card->OnPointerEvent(down) || !card->OnPointerEvent(up)) {
    return false;
  }
  lume::Widget::SetClickTarget(nullptr);
  return first == 1 && second == 1;
}

auto TestWidgetClickSelfRemoval() -> bool {
  auto root = MakeRoot();
  auto card = std::make_shared<lume::Widget>();
  card->SetWidth(100.0F);
  card->SetHeight(50.0F);
  root->AddChild(card);
  root->Layout(400.0F, 300.0F);

  const std::weak_ptr<lume::Widget> weak_card = card;
  int clicks = 0;
  card->SetOnClick([&clicks, &root, &card] {
    ++clicks;
    // Drop every external owner from inside the callback.
    root->RemoveChild(card);
    card.reset();
  });

  lume::Widget::SetClickTarget(card.get());
  const auto down = MakePointer(lume::PointerAction::kDown, 10.0F, 10.0F);
  const auto up = MakePointer(lume::PointerAction::kUp, 10.0F, 10.0F);
  if (card->OnPointerEvent(down)) {
    return false;
  }
  // The widget is pinned for the call; it is destroyed when the call returns.
  if (!card->OnPointerEvent(up)) {
    return false;
  }
  return clicks == 1 && card == nullptr && weak_card.expired() && root->Children().empty();
}

auto TestButtonClickSelfRemoval() -> bool {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(200.0F);
  root->SetHeight(100.0F);
  auto button = std::make_shared<lume::Button>("Go");
  root->AddChild(button);
  root->Layout(200.0F, 100.0F);

  const std::weak_ptr<lume::Button> weak_button = button;
  int clicks = 0;
  button->SetOnClick([&clicks, &root, &button] {
    ++clicks;
    root->RemoveChild(button);
    button.reset();
  });

  lume::Widget::SetClickTarget(button.get());
  const auto down = MakePointer(lume::PointerAction::kDown, 10.0F, 10.0F);
  const auto up = MakePointer(lume::PointerAction::kUp, 10.0F, 10.0F);
  if (!button->OnPointerEvent(down) || !button->OnPointerEvent(up)) {
    return false;
  }
  return clicks == 1 && button == nullptr && weak_button.expired();
}

auto TestTextFieldChangedCallbackReplacement() -> bool {
  auto field = std::make_shared<lume::TextField>("");
  int first = 0;
  int second = 0;
  std::string first_text;
  std::string second_text;
  field->SetOnChanged([&first, &first_text, &second, &second_text, &field](std::string_view text) {
    ++first;
    first_text.assign(text);
    field->SetOnChanged([&second, &second_text](std::string_view value) {
      ++second;
      second_text.assign(value);
    });
  });

  field->SetText("a");
  if (first != 1 || second != 0 || first_text != "a") {
    return false;
  }
  field->SetText("ab");
  return first == 1 && second == 1 && second_text == "ab";
}

auto TestTextFieldChangedSelfRemoval() -> bool {
  auto root = MakeRoot();
  auto field = std::make_shared<lume::TextField>("");
  root->AddChild(field);
  root->Layout(400.0F, 300.0F);

  const std::weak_ptr<lume::TextField> weak_field = field;
  int changes = 0;
  field->SetOnChanged([&changes, &root, &field](std::string_view) {
    ++changes;
    root->RemoveChild(field);
    field.reset();
  });

  field->SetText("gone");
  if (changes != 1 || field != nullptr || !weak_field.expired() || !root->Children().empty()) {
    return false;
  }

  // The same removal path through keyboard insertion must also be safe.
  auto second = std::make_shared<lume::TextField>("");
  root->AddChild(second);
  const std::weak_ptr<lume::TextField> weak_second = second;
  int second_changes = 0;
  second->SetOnChanged([&second_changes, &root, &second](std::string_view) {
    ++second_changes;
    root->RemoveChild(second);
    second.reset();
  });
  (void)second->OnKeyEvent(MakeChar(U'x'));
  return second_changes == 1 && second == nullptr && weak_second.expired();
}

auto TestTextFieldSubmitCallbackReplacement() -> bool {
  auto field = std::make_shared<lume::TextField>("");
  int first = 0;
  int second = 0;
  std::string submitted;
  field->SetOnSubmit([&first, &submitted, &second, &field](std::string_view text) {
    ++first;
    submitted.assign(text);
    field->SetOnSubmit([&second](std::string_view) { ++second; });
  });
  field->SetText("ok");

  (void)field->OnKeyEvent(MakeKey(lume::KeyCode::kEnter));
  if (first != 1 || second != 0 || submitted != "ok") {
    return false;
  }
  (void)field->OnKeyEvent(MakeKey(lume::KeyCode::kEnter));
  return first == 1 && second == 1;
}

auto TestTextFieldSubmitSelfRemoval() -> bool {
  auto root = MakeRoot();
  auto field = std::make_shared<lume::TextField>("");
  root->AddChild(field);
  root->Layout(400.0F, 300.0F);
  field->SetText("bye");

  const std::weak_ptr<lume::TextField> weak_field = field;
  int submits = 0;
  field->SetOnSubmit([&submits, &root, &field](std::string_view) {
    ++submits;
    root->RemoveChild(field);
    field.reset();
  });

  (void)field->OnKeyEvent(MakeKey(lume::KeyCode::kEnter));
  return submits == 1 && field == nullptr && weak_field.expired() && root->Children().empty();
}

auto TestGestureTapSelfRemoval() -> bool {
  auto root = MakeRoot();
  auto detector = std::make_shared<lume::GestureDetector>();
  detector->SetWidth(200.0F);
  detector->SetHeight(100.0F);
  root->AddChild(detector);
  root->Layout(400.0F, 300.0F);

  const std::weak_ptr<lume::GestureDetector> weak_detector = detector;
  int taps = 0;
  detector->SetOnTap([&taps, &root, &detector] {
    ++taps;
    root->RemoveChild(detector);
    detector.reset();
  });

  const auto down = MakePointer(lume::PointerAction::kDown, 20.0F, 20.0F);
  const auto up = MakePointer(lume::PointerAction::kUp, 20.0F, 20.0F);
  (void)detector->OnPointerEvent(down);
  if (!detector->OnPointerEvent(up)) {
    return false;
  }
  return taps == 1 && detector == nullptr && weak_detector.expired() && root->Children().empty();
}

auto TestGestureDragCallbackSnapshot() -> bool {
  auto root = MakeRoot();
  auto detector = std::make_shared<lume::GestureDetector>();
  detector->SetWidth(200.0F);
  detector->SetHeight(100.0F);
  root->AddChild(detector);
  root->Layout(400.0F, 300.0F);

  int starts = 0;
  int old_updates = 0;
  int new_updates = 0;
  // The drag start replaces on_drag_update; the event that started the drag
  // must still run the callbacks that were installed when it arrived.
  detector->SetOnDragStart([&starts, &detector, &new_updates] {
    ++starts;
    detector->SetOnDragUpdate([&new_updates](float, float) { ++new_updates; });
  });
  detector->SetOnDragUpdate([&old_updates](float, float) { ++old_updates; });

  (void)detector->OnPointerEvent(MakePointer(lume::PointerAction::kDown, 20.0F, 20.0F));
  (void)detector->OnPointerEvent(MakePointer(lume::PointerAction::kMove, 40.0F, 20.0F));
  if (starts != 1 || old_updates != 1 || new_updates != 0) {
    return false;
  }
  (void)detector->OnPointerEvent(MakePointer(lume::PointerAction::kMove, 60.0F, 20.0F));
  return starts == 1 && old_updates == 1 && new_updates == 1;
}

auto TestGestureDragStartRemoval() -> bool {
  auto root = MakeRoot();
  auto detector = std::make_shared<lume::GestureDetector>();
  detector->SetWidth(200.0F);
  detector->SetHeight(100.0F);
  root->AddChild(detector);
  root->Layout(400.0F, 300.0F);

  const std::weak_ptr<lume::GestureDetector> weak_detector = detector;
  int starts = 0;
  int updates = 0;
  detector->SetOnDragStart([&starts, &root, &detector] {
    ++starts;
    root->RemoveChild(detector);
    detector.reset();
  });
  detector->SetOnDragUpdate([&updates](float, float) { ++updates; });

  (void)detector->OnPointerEvent(MakePointer(lume::PointerAction::kDown, 20.0F, 20.0F));
  // The detector is pinned for this call, so the snapshotted update still runs
  // and the object is destroyed when the call returns.
  (void)detector->OnPointerEvent(MakePointer(lume::PointerAction::kMove, 40.0F, 20.0F));
  return starts == 1 && updates == 1 && detector == nullptr && weak_detector.expired();
}

}  // namespace

auto main() -> int {
  const bool ok = TestWidgetClickCallbackReplacement() && TestWidgetClickSelfRemoval() &&
                  TestButtonClickSelfRemoval() && TestTextFieldChangedCallbackReplacement() &&
                  TestTextFieldChangedSelfRemoval() && TestTextFieldSubmitCallbackReplacement() &&
                  TestTextFieldSubmitSelfRemoval() && TestGestureTapSelfRemoval() &&
                  TestGestureDragCallbackSnapshot() && TestGestureDragStartRemoval();
  if (!ok) {
    return 1;
  }

  std::println("test_widget_callbacks: ok");
  return 0;
}
