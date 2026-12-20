// TextField selection (#71): Shift+arrow extension, Ctrl+A, Backspace/Delete
// removal, the programmatic selection API, mouse click/drag selection through
// the tree's pointer capture, pointer-aware drags, and the painted highlight.
#include "test_support.h"

import std;
import lume;

namespace {

auto MakeKey(lume::KeyCode code, lume::KeyModifiers modifiers = {}) -> lume::KeyEvent {
  lume::KeyEvent event;
  event.action = lume::KeyAction::kDown;
  event.code = code;
  event.modifiers = modifiers;
  return event;
}

auto MakeChar(char32_t character) -> lume::KeyEvent {
  lume::KeyEvent event;
  event.action = lume::KeyAction::kChar;
  event.character = character;
  return event;
}

auto Shift() -> lume::KeyModifiers {
  lume::KeyModifiers modifiers;
  modifiers.shift = true;
  return modifiers;
}

auto Ctrl() -> lume::KeyModifiers {
  lume::KeyModifiers modifiers;
  modifiers.ctrl = true;
  return modifiers;
}

auto MakePointer(lume::PointerAction action, float x, float y, std::uint32_t pointer_id = 0)
    -> lume::PointerEvent {
  lume::PointerEvent event;
  event.action = action;
  event.button = lume::PointerButton::kLeft;
  event.x = x;
  event.y = y;
  event.pointer_id = pointer_id;
  return event;
}

auto Near(float actual, float expected) -> bool {
  return std::abs(actual - expected) <= 0.01F;
}

auto SameSelection(const lume::TextSelection& selection, std::size_t start, std::size_t end)
    -> bool {
  return selection.start == start && selection.end == end;
}

struct FieldFixture {
  std::shared_ptr<lume::Column> root;
  std::shared_ptr<lume::TextField> field;
};

auto MakeField(float width = 300.0F, float height = 44.0F) -> FieldFixture {
  FieldFixture fixture;
  fixture.root = std::make_shared<lume::Column>();
  fixture.root->SetWidth(width);
  fixture.root->SetHeight(height);
  fixture.field = std::make_shared<lume::TextField>("");
  fixture.root->AddChild(fixture.field);
  return fixture;
}

// Moves the caret to a UTF-8 byte offset (collapsing any selection) and returns
// the resulting absolute caret x, which is also the x a click must land on to
// resolve to that offset.
auto BoundaryX(lume::TextField& field, std::size_t index) -> float {
  field.SetSelection(index, index);
  return field.CaretX();
}

auto PaintTreeInto(lume::Frame& frame, const lume::Widget& root) -> void {
  frame.BeginPass(lume::Frame::kCommandBudgetDefault);
  frame.viewport = {root.Bounds().Width(), root.Bounds().Height()};
  lume::PaintContext context(frame);
  root.PaintTree(context);
}

auto CountType(const lume::Frame& frame, lume::RenderCommandType type) -> std::size_t {
  std::size_t count = 0;
  for (const lume::RenderCommand& command : frame.commands) {
    if (command.type == type) {
      ++count;
    }
  }
  return count;
}

auto FindCommand(const lume::Frame& frame, lume::RenderCommandType type, const lume::Rgba8& color)
    -> const lume::RenderCommand* {
  for (const lume::RenderCommand& command : frame.commands) {
    if (command.type == type && command.color == color) {
      return &command;
    }
  }
  return nullptr;
}

auto FindText(const lume::Frame& frame, std::string_view text) -> const lume::RenderCommand* {
  for (const lume::RenderCommand& command : frame.commands) {
    if (command.type == lume::RenderCommandType::kText && command.text == text) {
      return &command;
    }
  }
  return nullptr;
}

LUME_TEST(shift_arrows_extend_and_collapse_selection) {
  const FieldFixture fixture = MakeField();
  const auto& field = fixture.field;
  lume::WidgetTree tree;
  tree.Mount(fixture.root);
  fixture.root->Layout(300.0F, 44.0F);
  field->SetText("hello");
  field->RequestFocus();
  LUME_CHECK(SameSelection(field->GetSelection(), 5, 5));
  LUME_CHECK_EQ(field->Cursor(), std::size_t{5});
  LUME_CHECK_EQ(field->SelectionAnchor(), std::size_t{5});

  // Shift+Left extends from the caret where the selection started.
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kLeft, Shift())));
  LUME_CHECK(SameSelection(field->GetSelection(), 4, 5));
  LUME_CHECK_EQ(field->Cursor(), std::size_t{4});
  LUME_CHECK_EQ(field->SelectionAnchor(), std::size_t{5});
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kLeft, Shift())));
  LUME_CHECK(SameSelection(field->GetSelection(), 3, 5));
  LUME_CHECK_EQ(field->Cursor(), std::size_t{3});
  LUME_CHECK_EQ(field->SelectionAnchor(), std::size_t{5});

  // Shift+Right shrinks the selection; the anchor stays at 5, so moving back
  // past it and out again extends from the same anchor.
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kRight, Shift())));
  LUME_CHECK(SameSelection(field->GetSelection(), 4, 5));
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kRight, Shift())));
  LUME_CHECK(SameSelection(field->GetSelection(), 5, 5));
  LUME_CHECK_EQ(field->SelectionAnchor(), std::size_t{5});
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kLeft, Shift())));
  LUME_CHECK(SameSelection(field->GetSelection(), 4, 5));

  // Left without Shift collapses a selection to its start; a second Left moves
  // the caret and collapses the anchor.
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kLeft)));
  LUME_CHECK(SameSelection(field->GetSelection(), 4, 4));
  LUME_CHECK_EQ(field->SelectionAnchor(), std::size_t{4});
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kLeft)));
  LUME_CHECK(SameSelection(field->GetSelection(), 3, 3));

  // Right without Shift on a selection collapses to its end.
  field->SetSelection(1, 4);
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kRight)));
  LUME_CHECK(SameSelection(field->GetSelection(), 4, 4));
  LUME_CHECK_EQ(field->Cursor(), std::size_t{4});
  field->SetSelection(1, 4);
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kLeft)));
  LUME_CHECK(SameSelection(field->GetSelection(), 1, 1));
  LUME_CHECK_EQ(field->Text(), "hello");
  tree.Unmount();
}

LUME_TEST(ctrl_a_select_all_typing_and_delete_replace_selection) {
  const FieldFixture fixture = MakeField();
  const auto& field = fixture.field;
  lume::WidgetTree tree;
  tree.Mount(fixture.root);
  fixture.root->Layout(300.0F, 44.0F);
  field->SetText("abcdef");
  field->RequestFocus();

  // Shift+A / plain A is not a shortcut; Ctrl+A selects everything.
  LUME_CHECK(!tree.DispatchKey(MakeKey(lume::KeyCode::kA)));
  LUME_CHECK(SameSelection(field->GetSelection(), 6, 6));
  LUME_CHECK(!tree.DispatchKey(MakeKey(lume::KeyCode::kA, Shift())));
  LUME_CHECK(SameSelection(field->GetSelection(), 6, 6));
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kA, Ctrl())));
  LUME_CHECK(SameSelection(field->GetSelection(), 0, 6));
  LUME_CHECK_EQ(field->SelectionAnchor(), std::size_t{0});
  LUME_CHECK_EQ(field->Cursor(), std::size_t{6});

  // Typing replaces the selection and leaves the caret after the typed text.
  LUME_CHECK(tree.DispatchKey(MakeChar(U'X')));
  LUME_CHECK_EQ(field->Text(), "X");
  LUME_CHECK(SameSelection(field->GetSelection(), 1, 1));
  LUME_CHECK_EQ(field->Cursor(), std::size_t{1});

  // Backspace with a selection removes only the selection.
  field->SetText("hello");
  field->SetSelection(1, 4);
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kBackspace)));
  LUME_CHECK_EQ(field->Text(), "ho");
  LUME_CHECK(SameSelection(field->GetSelection(), 1, 1));
  LUME_CHECK_EQ(field->Cursor(), std::size_t{1});

  // Delete with a selection removes only the selection.
  field->SetText("hello");
  field->SetSelection(1, 4);
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kDelete)));
  LUME_CHECK_EQ(field->Text(), "ho");
  LUME_CHECK(SameSelection(field->GetSelection(), 1, 1));

  // Collapsed Delete still removes the next code point, collapsed Backspace the
  // previous one.
  field->SetText("ab");
  field->SetSelection(0, 0);
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kDelete)));
  LUME_CHECK_EQ(field->Text(), "b");
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kBackspace)));
  LUME_CHECK_EQ(field->Text(), "b");
  field->SetSelection(1, 1);
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kBackspace)));
  LUME_CHECK_EQ(field->Text(), "");

  // Ctrl+A then Backspace clears the whole field.
  field->SetText("gone");
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kA, Ctrl())));
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kBackspace)));
  LUME_CHECK_EQ(field->Text(), "");
  LUME_CHECK(SameSelection(field->GetSelection(), 0, 0));
  tree.Unmount();
}

LUME_TEST(programmatic_selection_api_clamps_and_snaps_utf8) {
  auto field = std::make_shared<lume::TextField>("");
  // Byte layout: 'a' at [0,1), 'e-acute' at [1,3), CJK 'shi' at [3,6).
  field->SetText("a\xC3\xA9\xE4\xB8\x96");
  LUME_CHECK_EQ(field->Text().size(), std::size_t{6});
  LUME_CHECK(SameSelection(field->GetSelection(), 6, 6));

  field->SelectAll();
  LUME_CHECK(SameSelection(field->GetSelection(), 0, 6));
  LUME_CHECK_EQ(field->SelectionAnchor(), std::size_t{0});
  LUME_CHECK_EQ(field->Cursor(), std::size_t{6});

  // ClearSelection collapses at the caret (the focus end) without moving it.
  field->ClearSelection();
  LUME_CHECK(SameSelection(field->GetSelection(), 6, 6));
  LUME_CHECK_EQ(field->Cursor(), std::size_t{6});

  // Offsets inside a multi-byte code point snap down to its boundary.
  field->SetSelection(2, 3);
  LUME_CHECK(SameSelection(field->GetSelection(), 1, 3));
  field->SetSelection(4, 5);
  LUME_CHECK(SameSelection(field->GetSelection(), 3, 3));
  field->SetSelection(5, 6);
  LUME_CHECK(SameSelection(field->GetSelection(), 3, 6));
  // Reversed arguments normalize to an ordered range.
  field->SetSelection(6, 2);
  LUME_CHECK(SameSelection(field->GetSelection(), 1, 6));
  // Out-of-range arguments clamp to the text length.
  field->SetSelection(99, 100);
  LUME_CHECK(SameSelection(field->GetSelection(), 6, 6));
  field->SetSelection(4, 99);
  LUME_CHECK(SameSelection(field->GetSelection(), 3, 6));
  LUME_CHECK_EQ(field->Text(), "a\xC3\xA9\xE4\xB8\x96");

  // A backwards selection (Shift+Left) reports the ordered range but keeps the
  // anchor at the old caret and the cursor at the moving end.
  lume::WidgetTree tree;
  tree.Mount(field);
  field->Layout(300.0F, 44.0F);
  field->SetText("a\xC3\xA9");
  field->RequestFocus();
  field->SetSelection(3, 3);
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kLeft, Shift())));
  LUME_CHECK(SameSelection(field->GetSelection(), 1, 3));
  LUME_CHECK_EQ(field->SelectionAnchor(), std::size_t{3});
  LUME_CHECK_EQ(field->Cursor(), std::size_t{1});
  // ClearSelection collapses at the cursor, not at the end.
  field->ClearSelection();
  LUME_CHECK(SameSelection(field->GetSelection(), 1, 1));
  // Backspace removes the whole selected code point, never half of it.
  field->SetSelection(1, 3);
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kBackspace)));
  LUME_CHECK_EQ(field->Text(), "a");
  tree.Unmount();
}

LUME_TEST(mouse_click_and_drag_select_text_with_pointer_capture) {
  const FieldFixture fixture = MakeField();
  const auto& field = fixture.field;
  lume::WidgetTree tree;
  tree.Mount(fixture.root);
  fixture.root->Layout(300.0F, 44.0F);
  field->SetText("hello world");
  const float x2 = BoundaryX(*field, 2);
  const float x3 = BoundaryX(*field, 3);
  const float x4 = BoundaryX(*field, 4);
  const float x6 = BoundaryX(*field, 6);
  const float x7 = BoundaryX(*field, 7);
  const float x8 = BoundaryX(*field, 8);
  const float x9 = BoundaryX(*field, 9);

  // Clicking places the caret at the nearest boundary and starts a collapsed
  // anchor there; the tree captures the field for the pointer.
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, x2, 20.0F)));
  LUME_CHECK(tree.Focused() == field);
  LUME_CHECK(tree.PointerCapture() == field);
  LUME_CHECK(SameSelection(field->GetSelection(), 2, 2));
  LUME_CHECK_EQ(field->Cursor(), std::size_t{2});

  // A captured drag extends from the anchor to the boundary under the pointer.
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, x6, 20.0F)));
  LUME_CHECK(SameSelection(field->GetSelection(), 2, 6));
  LUME_CHECK_EQ(field->SelectionAnchor(), std::size_t{2});
  LUME_CHECK_EQ(field->Cursor(), std::size_t{6});
  LUME_CHECK(tree.PointerCapture() == field);
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, x6, 20.0F)));
  LUME_CHECK(tree.PointerCapture() == nullptr);
  LUME_CHECK(SameSelection(field->GetSelection(), 2, 6));
  LUME_CHECK_EQ(field->Text(), "hello world");

  // A new press collapses the old selection at the click position.
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, x8, 20.0F)));
  LUME_CHECK(SameSelection(field->GetSelection(), 8, 8));
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, x8, 20.0F)));

  // Dragging backwards keeps the anchor at the press and moves the cursor.
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, x9, 20.0F)));
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, x3, 20.0F)));
  LUME_CHECK(SameSelection(field->GetSelection(), 3, 9));
  LUME_CHECK_EQ(field->SelectionAnchor(), std::size_t{9});
  LUME_CHECK_EQ(field->Cursor(), std::size_t{3});
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, x3, 20.0F)));
  LUME_CHECK(SameSelection(field->GetSelection(), 3, 9));

  // Dragging past either edge clamps to the text end/start; the tree keeps
  // routing captured moves even outside the field, and the release is consumed
  // even when it lands outside.
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, x4, 20.0F)));
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, 2000.0F, 20.0F)));
  LUME_CHECK(SameSelection(field->GetSelection(), 4, 11));
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, -500.0F, 20.0F)));
  LUME_CHECK(SameSelection(field->GetSelection(), 0, 4));
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, -500.0F, 20.0F)));
  LUME_CHECK(tree.PointerCapture() == nullptr);
  LUME_CHECK(SameSelection(field->GetSelection(), 0, 4));

  // A second pointer touching the field mid-drag is consumed without resetting
  // the anchor; its release must not cancel the first pointer's drag.
  const float x5 = BoundaryX(*field, 5);
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, x2, 20.0F, 1)));
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, x5, 20.0F, 1)));
  LUME_CHECK(SameSelection(field->GetSelection(), 2, 5));
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kDown, x8, 20.0F, 2)));
  LUME_CHECK(SameSelection(field->GetSelection(), 2, 5));
  LUME_CHECK(!tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, x7, 20.0F, 2)));
  LUME_CHECK(SameSelection(field->GetSelection(), 2, 5));
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, x7, 20.0F, 2)));
  LUME_CHECK(tree.PointerCapture(2U) == nullptr);
  LUME_CHECK(tree.PointerCapture(1U) == field);
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kMove, x7, 20.0F, 1)));
  LUME_CHECK(SameSelection(field->GetSelection(), 2, 7));
  LUME_CHECK(tree.DispatchPointer(MakePointer(lume::PointerAction::kUp, x7, 20.0F, 1)));
  LUME_CHECK(SameSelection(field->GetSelection(), 2, 7));
  LUME_CHECK(tree.PointerCapture(1U) == nullptr);
  tree.Unmount();
}

LUME_TEST(selection_is_painted_inside_a_clip_to_the_inner_bounds) {
  const FieldFixture fixture = MakeField(200.0F, 44.0F);
  const auto& field = fixture.field;
  lume::WidgetTree tree;
  tree.Mount(fixture.root);
  fixture.root->Layout(200.0F, 44.0F);
  field->SetText("abcdefghij");
  field->RequestFocus();
  field->SelectAll();

  const lume::Rect content = field->ContentBounds();
  LUME_CHECK_EQ(content.left, 12.0F);
  LUME_CHECK_EQ(content.right, 188.0F);
  LUME_CHECK_EQ(content.top, 0.0F);
  LUME_CHECK_EQ(content.bottom, 44.0F);

  lume::Frame frame;
  PaintTreeInto(frame, *fixture.root);
  LUME_CHECK_EQ(CountType(frame, lume::RenderCommandType::kSave),
                CountType(frame, lume::RenderCommandType::kRestore));

  // The text area is clipped to the inner field bounds, with the clip bracket
  // inside the root paint.
  const lume::RenderCommand* clip = nullptr;
  for (const lume::RenderCommand& command : frame.commands) {
    if (command.type == lume::RenderCommandType::kClipRect) {
      clip = &command;
      break;
    }
  }
  LUME_CHECK(clip != nullptr);
  LUME_CHECK(clip != nullptr && clip->rect == content);

  // The selection highlight spans the selected prefix and is drawn with the
  // selection color; its right edge is the caret x at the selection end.
  const lume::Rgba8 highlight_color =
      lume::Rgba8::FromColor(lume::Color::FromRgba8(58, 106, 178, 160));
  const lume::RenderCommand* highlight =
      FindCommand(frame, lume::RenderCommandType::kRect, highlight_color);
  LUME_CHECK(highlight != nullptr);
  if (highlight != nullptr) {
    LUME_CHECK(Near(highlight->rect.left, content.left));
    LUME_CHECK(Near(highlight->rect.right, field->CaretX()));
    LUME_CHECK(Near(highlight->rect.top, 8.0F));
    LUME_CHECK(Near(highlight->rect.bottom, 36.0F));
    LUME_CHECK(highlight->rect.Width() > 0.0F);
  }

  // The committed text is still recorded once, and the caret is drawn when the
  // field is focused.
  LUME_CHECK(FindText(frame, "abcdefghij") != nullptr);
  const lume::Rgba8 caret_color = lume::Rgba8::FromColor(lume::Color::FromRgba8(88, 166, 255));
  LUME_CHECK(FindCommand(frame, lume::RenderCommandType::kRect, caret_color) != nullptr);

  // Clearing the selection removes the highlight from the next paint.
  field->ClearSelection();
  lume::Frame cleared;
  PaintTreeInto(cleared, *fixture.root);
  LUME_CHECK(FindCommand(cleared, lume::RenderCommandType::kRect, highlight_color) == nullptr);
  tree.Unmount();
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
