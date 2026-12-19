#include "test_support.h"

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

// Mounts one TextField, lays it out, and gives it keyboard focus so key
// events reach it through the production WidgetTree dispatch path.
auto MountFocusedField(lume::WidgetTree& tree) -> std::shared_ptr<lume::TextField> {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(200.0F);
  root->SetHeight(44.0F);
  root->SetAlignItems(lume::AlignItems::kStretch);
  auto field = std::make_shared<lume::TextField>("");
  root->AddChild(field);
  tree.Mount(root);
  root->Layout(200.0F, 44.0F);
  field->RequestFocus();
  return field;
}

// A SetText inside on_changed replaces text_ while the outer callback still
// holds its argument. The argument must remain the pre-edit snapshot, even
// after the re-entrant edit has finished.
LUME_TEST(changed_callback_reads_pre_edit_snapshot_after_set_text) {
  auto field = std::make_shared<lume::TextField>("");
  int calls = 0;
  std::string seen_before_edit;
  std::string seen_after_edit;
  field->SetOnChanged([&field, &calls, &seen_before_edit, &seen_after_edit](std::string_view text) {
    ++calls;
    if (calls == 1) {
      seen_before_edit.assign(text);
      // Replaces text_ and invalidates any view into the old member storage.
      field->SetText("new");
      seen_after_edit.assign(text);
    }
  });

  field->SetText("old");
  LUME_CHECK_EQ(calls, 2);
  LUME_CHECK_EQ(field->Text(), std::string{"new"});
  LUME_CHECK_EQ(seen_before_edit, std::string{"old"});
  LUME_CHECK_EQ(seen_after_edit, std::string{"old"});
}

// Heap-backed text is freed when SetText replaces text_. The callback's view
// must refer to the owned snapshot rather than the replaced member buffer.
LUME_TEST(changed_callback_keeps_heap_text_alive) {
  auto field = std::make_shared<lume::TextField>("");
  const std::string original(256, 'a');
  const std::string replacement(256, 'b');
  int calls = 0;
  std::string seen_after_edit;
  field->SetOnChanged([&field, &calls, &seen_after_edit, &replacement](std::string_view text) {
    ++calls;
    if (calls == 1) {
      field->SetText(replacement);
      seen_after_edit.assign(text);
    }
  });

  field->SetText(original);
  LUME_CHECK_EQ(calls, 2);
  LUME_CHECK_EQ(field->Text(), replacement);
  LUME_CHECK_EQ(seen_after_edit, original);
}

// Typing goes through InsertCharacter -> NotifyChanged; SetText from the
// callback must not invalidate the view for the rest of that callback.
LUME_TEST(typing_changed_callback_reads_pre_edit_snapshot) {
  lume::WidgetTree tree;
  auto field = MountFocusedField(tree);
  LUME_CHECK(tree.IsFocused(field.get()));

  int calls = 0;
  std::string seen_before_edit;
  std::string seen_after_edit;
  field->SetOnChanged([&field, &calls, &seen_before_edit, &seen_after_edit](std::string_view text) {
    ++calls;
    if (calls == 1) {
      seen_before_edit.assign(text);
      field->SetText("reset");
      seen_after_edit.assign(text);
    }
  });

  LUME_CHECK(tree.DispatchKey(MakeChar(U'x')));
  LUME_CHECK_EQ(calls, 2);
  LUME_CHECK_EQ(field->Text(), std::string{"reset"});
  LUME_CHECK_EQ(seen_before_edit, std::string{"x"});
  LUME_CHECK_EQ(seen_after_edit, std::string{"x"});
}

// Enter invokes on_submit with a view into an owned snapshot. The callback
// calls SetText and then reads its argument: it sees the pre-submit text, the
// field holds the new text, and on_changed sees the new text once.
LUME_TEST(submit_callback_reads_pre_edit_snapshot_after_set_text) {
  lume::WidgetTree tree;
  auto field = MountFocusedField(tree);
  std::vector<std::string> changed;
  field->SetOnChanged([&changed](std::string_view text) { changed.emplace_back(text); });
  field->SetText("draft");
  changed.clear();

  int submits = 0;
  std::string seen_before_edit;
  std::string seen_after_edit;
  field->SetOnSubmit(
      [&field, &submits, &seen_before_edit, &seen_after_edit](std::string_view text) {
        ++submits;
        seen_before_edit.assign(text);
        field->SetText("submitted");
        seen_after_edit.assign(text);
      });

  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kEnter)));
  LUME_CHECK_EQ(submits, 1);
  LUME_CHECK_EQ(field->Text(), std::string{"submitted"});
  LUME_CHECK_EQ(seen_before_edit, std::string{"draft"});
  LUME_CHECK_EQ(seen_after_edit, std::string{"draft"});
  LUME_CHECK_EQ(changed.size(), std::size_t{1});
  if (!changed.empty()) {
    LUME_CHECK_EQ(changed.front(), std::string{"submitted"});
  }
}

// The same guarantee for heap-backed text on submit: replacing the member
// string frees its old buffer, so the argument must come from the snapshot.
LUME_TEST(submit_callback_keeps_heap_text_alive) {
  lume::WidgetTree tree;
  auto field = MountFocusedField(tree);
  const std::string original(256, 'd');
  const std::string replacement(256, 's');
  field->SetText(original);

  std::string seen_after_edit;
  field->SetOnSubmit([&field, &seen_after_edit, &replacement](std::string_view text) {
    field->SetText(replacement);
    seen_after_edit.assign(text);
  });

  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kEnter)));
  LUME_CHECK_EQ(field->Text(), replacement);
  LUME_CHECK_EQ(seen_after_edit, original);
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
