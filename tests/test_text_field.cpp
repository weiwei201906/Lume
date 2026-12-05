import std;
import lume;

auto main() -> int {
  lume::Widget::ClearFocus();

  auto field = std::make_shared<lume::TextField>("Year");
  field->SetWidth(200.0F);
  field->Layout(200.0F, 44.0F);

  lume::PointerEvent down;
  down.action = lume::PointerAction::kDown;
  down.button = lume::PointerButton::kLeft;
  down.x = 20.0F;
  down.y = 20.0F;
  if (!field->OnPointerEvent(down)) {
    return 1;
  }
  if (lume::Widget::Focused().get() != field.get()) {
    return 1;
  }

  for (const char32_t character : {U'2', U'0', U'2', U'6'}) {
    lume::KeyEvent event;
    event.action = lume::KeyAction::kChar;
    event.character = character;
    (void)field->OnKeyEvent(event);
  }
  if (field->Text() != "2026") {
    return 1;
  }

  lume::KeyEvent backspace;
  backspace.action = lume::KeyAction::kDown;
  backspace.code = lume::KeyCode::kBackspace;
  (void)field->OnKeyEvent(backspace);
  if (field->Text() != "202") {
    return 1;
  }

  bool submitted = false;
  field->SetOnSubmit([&submitted](std::string_view text) { submitted = text == "202"; });
  lume::KeyEvent enter;
  enter.action = lume::KeyAction::kDown;
  enter.code = lume::KeyCode::kEnter;
  (void)field->OnKeyEvent(enter);
  if (!submitted) {
    return 1;
  }

  std::println("test_text_field: ok");
  return 0;
}
