// UTF-8 cursor and deletion behavior through WidgetTree dispatch.
import std;
import lume;

namespace {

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

  auto field = std::make_shared<lume::TextField>("");
  root->AddChild(field);

  lume::WidgetTree tree;
  tree.Mount(root);
  root->Layout(200.0F, 44.0F);

  lume::PointerEvent down;
  down.action = lume::PointerAction::kDown;
  down.button = lume::PointerButton::kLeft;
  down.x = 10.0F;
  down.y = 10.0F;
  if (!tree.DispatchPointer(down)) {
    return 1;
  }

  field->SetText("a\xC3\xA9");
  (void)tree.DispatchKey(MakeKey(lume::KeyCode::kBackspace));
  if (field->Text() != "a") {
    return 1;
  }

  field->SetText("\xC3\xA9");
  (void)tree.DispatchKey(MakeKey(lume::KeyCode::kBackspace));
  if (!field->Text().empty()) {
    return 1;
  }

  field->SetText("a\xC3\xA9");
  (void)tree.DispatchKey(MakeKey(lume::KeyCode::kLeft));
  (void)tree.DispatchKey(MakeKey(lume::KeyCode::kBackspace));
  if (field->Text() != "\xC3\xA9") {
    return 1;
  }

  std::println("test_text_field_utf8: ok");
  return 0;
}
