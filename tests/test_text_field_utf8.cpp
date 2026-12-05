import std;
import lume;

auto main() -> int {
  lume::Widget::ClearFocus();
  auto field = std::make_shared<lume::TextField>("");
  field->SetWidth(200.0F);
  field->Layout(200.0F, 44.0F);

  lume::PointerEvent down;
  down.action = lume::PointerAction::kDown;
  down.x = 10.0F;
  down.y = 10.0F;
  (void)field->OnPointerEvent(down);

  field->SetText("a\xC3\xA9");
  lume::KeyEvent backspace;
  backspace.action = lume::KeyAction::kDown;
  backspace.code = lume::KeyCode::kBackspace;
  (void)field->OnKeyEvent(backspace);
  if (field->Text() != "a") {
    return 1;
  }

  field->SetText("\xC3\xA9");
  (void)field->OnKeyEvent(backspace);
  if (!field->Text().empty()) {
    return 1;
  }

  lume::KeyEvent left;
  left.action = lume::KeyAction::kDown;
  left.code = lume::KeyCode::kLeft;
  field->SetText("a\xC3\xA9");
  (void)field->OnKeyEvent(left);
  (void)field->OnKeyEvent(backspace);
  if (field->Text() != "\xC3\xA9") {
    return 1;
  }

  std::println("test_text_field_utf8: ok");
  return 0;
}
