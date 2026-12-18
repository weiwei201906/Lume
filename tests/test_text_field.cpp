// TextField focus and editing through WidgetTree pointer/key dispatch.
import std;
import lume;

namespace {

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

}  // namespace

auto main() -> int {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(200.0F);
  root->SetHeight(44.0F);
  root->SetAlignItems(lume::AlignItems::kStretch);

  auto field = std::make_shared<lume::TextField>("Year");
  root->AddChild(field);

  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(200.0F, 44.0F);

  lume::PointerEvent down;
  down.action = lume::PointerAction::kDown;
  down.button = lume::PointerButton::kLeft;
  down.x = 20.0F;
  down.y = 20.0F;
  if (!tree.DispatchPointer(down)) {
    return 1;
  }
  if (tree.Focused().get() != field.get() || !tree.IsFocused(field.get())) {
    return 1;
  }

  for (const char32_t character : {U'2', U'0', U'2', U'6'}) {
    if (!tree.DispatchKey(MakeChar(character))) {
      return 1;
    }
  }
  if (field->Text() != "2026") {
    return 1;
  }

  if (!tree.DispatchKey(MakeKey(lume::KeyCode::kBackspace))) {
    return 1;
  }
  if (field->Text() != "202") {
    return 1;
  }

  bool submitted = false;
  field->SetOnSubmit([&submitted](std::string_view text) { submitted = text == "202"; });
  if (!tree.DispatchKey(MakeKey(lume::KeyCode::kEnter)) || !submitted) {
    return 1;
  }

  // Escape clears focus through the tree; key events then go nowhere.
  if (!tree.DispatchKey(MakeKey(lume::KeyCode::kEscape))) {
    return 1;
  }
  if (tree.Focused() != nullptr || tree.IsFocused(field.get())) {
    return 1;
  }

  std::println("test_text_field: ok");
  return 0;
}
