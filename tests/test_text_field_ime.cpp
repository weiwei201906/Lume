// TextField IME preedit (#71): SetPreedit / CommitPreedit / ClearPreedit state,
// inline accent-colored preedit with an underline, commit at the caret
// (replacing a selection), key-event driven composition, and scroll accounting.
#include "test_support.h"

import std;
import lume;

namespace {

constexpr const char* kLongText = "abcdefghijklmnopqrstuvwxyz0123456789";
constexpr const char* kLongPreedit = "1234567890abcdefghijklmnop";

auto Near(float actual, float expected) -> bool {
  return std::abs(actual - expected) <= 0.01F;
}

auto MakeKey(lume::KeyCode code) -> lume::KeyEvent {
  lume::KeyEvent event;
  event.action = lume::KeyAction::kDown;
  event.code = code;
  return event;
}

auto MakePreedit(std::string text) -> lume::KeyEvent {
  lume::KeyEvent event;
  event.action = lume::KeyAction::kPreedit;
  event.text = std::move(text);
  return event;
}

auto MakeCommit(std::string text) -> lume::KeyEvent {
  lume::KeyEvent event;
  event.action = lume::KeyAction::kCommit;
  event.text = std::move(text);
  return event;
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

auto PaintTreeInto(lume::Frame& frame, const lume::Widget& root) -> void {
  frame.BeginPass(lume::Frame::kCommandBudgetDefault);
  frame.viewport = {root.Bounds().Width(), root.Bounds().Height()};
  lume::PaintContext context(frame);
  root.PaintTree(context);
}

auto FindText(const lume::Frame& frame, std::string_view text) -> const lume::RenderCommand* {
  for (const lume::RenderCommand& command : frame.commands) {
    if (command.type == lume::RenderCommandType::kText && command.text == text) {
      return &command;
    }
  }
  return nullptr;
}

auto CountCommands(const lume::Frame& frame, lume::RenderCommandType type, const lume::Rgba8& color)
    -> std::size_t {
  std::size_t count = 0;
  for (const lume::RenderCommand& command : frame.commands) {
    if (command.type == type && command.color == color) {
      ++count;
    }
  }
  return count;
}

auto MakeCountingCallback(int& calls, std::string& last) -> std::function<void(std::string_view)> {
  return [&calls, &last](std::string_view text) {
    ++calls;
    last.assign(text);
  };
}

LUME_TEST(preedit_paints_inline_at_caret_with_distinct_style_and_underline) {
  const FieldFixture fixture = MakeField();
  const auto& field = fixture.field;
  lume::WidgetTree tree;
  tree.Mount(fixture.root);
  fixture.root->Layout(300.0F, 44.0F);
  field->SetText("ab");
  field->RequestFocus();
  // Move the caret between 'a' and 'b' so the preedit must appear mid-text.
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kLeft)));
  LUME_CHECK_EQ(field->Cursor(), std::size_t{1});
  const float caret_at_one = field->CaretX();
  LUME_CHECK_EQ(field->ScrollOffset(), 0.0F);

  const std::uint64_t before = lume::GlobalSceneGeneration().Value();
  field->SetPreedit("cd");
  LUME_CHECK(lume::GlobalSceneGeneration().Value() != before);
  LUME_CHECK_EQ(field->Preedit(), "cd");
  LUME_CHECK_EQ(field->Text(), "ab");
  LUME_CHECK_EQ(field->Cursor(), std::size_t{1});
  // The caret is drawn after the preedit, so its x moved by the composition
  // width while the committed text and caret index are unchanged.
  const float caret_with_preedit = field->CaretX();
  LUME_CHECK(caret_with_preedit > caret_at_one + 0.5F);

  lume::Frame frame;
  PaintTreeInto(frame, *fixture.root);
  const lume::Rgba8 committed_color = lume::Rgba8::FromColor(lume::Color::FromRgba8(235, 238, 245));
  const lume::Rgba8 preedit_color = lume::Rgba8::FromColor(lume::Color::FromRgba8(140, 190, 255));
  const lume::Rgba8 caret_color = lume::Rgba8::FromColor(lume::Color::FromRgba8(88, 166, 255));
  const lume::RenderCommand* committed = FindText(frame, "ab");
  const lume::RenderCommand* composition = FindText(frame, "cd");
  LUME_CHECK(committed != nullptr);
  LUME_CHECK(composition != nullptr);
  if (composition != nullptr) {
    // Inline at the committed-text caret, in the accent color (distinct from
    // the committed text color).
    LUME_CHECK(Near(composition->rect.left, caret_at_one));
    LUME_CHECK(composition->color == preedit_color);
    LUME_CHECK(composition->color != committed_color);
  }
  if (committed != nullptr) {
    LUME_CHECK(committed->color == committed_color);
  }

  // The underline is a thin accent-colored rect under the composition and the
  // caret sits after it.
  bool underline_found = false;
  bool caret_found = false;
  for (const lume::RenderCommand& command : frame.commands) {
    if (command.type != lume::RenderCommandType::kRect) {
      continue;
    }
    if (command.color == preedit_color && Near(command.rect.Height(), 1.0F)) {
      underline_found = true;
      LUME_CHECK(Near(command.rect.left, caret_at_one));
      LUME_CHECK(Near(command.rect.right, caret_with_preedit));
    }
    if (command.color == caret_color && Near(command.rect.Width(), 1.5F)) {
      caret_found = true;
      LUME_CHECK(Near(command.rect.left, caret_with_preedit));
    }
  }
  LUME_CHECK(underline_found);
  LUME_CHECK(caret_found);

  // Cancelling removes the composition and puts the caret back at index 1.
  field->ClearPreedit();
  LUME_CHECK_EQ(field->Preedit(), "");
  LUME_CHECK_EQ(field->Text(), "ab");
  LUME_CHECK(Near(field->CaretX(), caret_at_one));
  lume::Frame cleared;
  PaintTreeInto(cleared, *fixture.root);
  LUME_CHECK(FindText(cleared, "cd") == nullptr);
  LUME_CHECK(FindText(cleared, "ab") != nullptr);
  LUME_CHECK_EQ(CountCommands(cleared, lume::RenderCommandType::kRect, preedit_color),
                std::size_t{0});
  tree.Unmount();
}

LUME_TEST(commit_preedit_inserts_at_caret_and_notifies_once) {
  const FieldFixture fixture = MakeField();
  const auto& field = fixture.field;
  lume::WidgetTree tree;
  tree.Mount(fixture.root);
  fixture.root->Layout(300.0F, 44.0F);
  int changed = 0;
  std::string last;
  field->SetOnChanged(MakeCountingCallback(changed, last));
  field->SetText("ab");
  LUME_CHECK_EQ(changed, 1);
  field->RequestFocus();
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kLeft)));
  const float caret_at_one = field->CaretX();

  // Composing never changes the text or fires on_changed.
  field->SetPreedit("cd");
  LUME_CHECK_EQ(changed, 1);
  LUME_CHECK_EQ(field->Text(), "ab");
  LUME_CHECK_EQ(last, "ab");
  const float caret_with_preedit = field->CaretX();

  const std::uint64_t before = lume::GlobalSceneGeneration().Value();
  field->CommitPreedit();
  LUME_CHECK(lume::GlobalSceneGeneration().Value() != before);
  LUME_CHECK_EQ(field->Text(), "acdb");
  LUME_CHECK_EQ(field->Preedit(), "");
  LUME_CHECK_EQ(field->Cursor(), std::size_t{3});
  LUME_CHECK(field->GetSelection().IsCollapsed());
  LUME_CHECK_EQ(field->SelectionAnchor(), std::size_t{3});
  LUME_CHECK_EQ(changed, 2);
  LUME_CHECK_EQ(last, "acdb");
  // The caret stays where the preedit caret was: committing swaps the accent
  // composition for the same number of committed characters.
  LUME_CHECK(Near(field->CaretX(), caret_with_preedit));
  LUME_CHECK(field->CaretX() > caret_at_one + 0.5F);

  // Committing with no preedit is a no-op and does not notify.
  LUME_CHECK(&field->CommitPreedit() == field.get());
  LUME_CHECK_EQ(changed, 2);
  LUME_CHECK_EQ(field->Text(), "acdb");

  // Clearing a preedit keeps the text and caret and does not notify.
  field->SetPreedit("zz");
  LUME_CHECK_EQ(changed, 2);
  const std::uint64_t before_clear = lume::GlobalSceneGeneration().Value();
  field->ClearPreedit();
  LUME_CHECK(lume::GlobalSceneGeneration().Value() != before_clear);
  LUME_CHECK_EQ(field->Preedit(), "");
  LUME_CHECK_EQ(field->Text(), "acdb");
  LUME_CHECK_EQ(changed, 2);
  LUME_CHECK_EQ(field->Cursor(), std::size_t{3});
  // An empty SetPreedit is the same no-op as ClearPreedit.
  field->SetPreedit("x");
  field->SetPreedit("");
  LUME_CHECK_EQ(field->Preedit(), "");
  LUME_CHECK_EQ(field->Text(), "acdb");
  tree.Unmount();
}

LUME_TEST(commit_preedit_replaces_the_selection) {
  const FieldFixture fixture = MakeField();
  const auto& field = fixture.field;
  lume::WidgetTree tree;
  tree.Mount(fixture.root);
  fixture.root->Layout(300.0F, 44.0F);
  int changed = 0;
  std::string last;
  field->SetOnChanged(MakeCountingCallback(changed, last));
  field->SetText("hello");
  field->SetSelection(1, 4);
  field->RequestFocus();

  // The composition is drawn at the selection focus; committing replaces the
  // selected range and leaves the caret after the inserted text.
  field->SetPreedit("X");
  LUME_CHECK_EQ(changed, 1);
  LUME_CHECK_EQ(field->Text(), "hello");
  field->CommitPreedit();
  LUME_CHECK_EQ(field->Text(), "hXo");
  LUME_CHECK_EQ(changed, 2);
  LUME_CHECK_EQ(last, "hXo");
  LUME_CHECK_EQ(field->Cursor(), std::size_t{2});
  LUME_CHECK_EQ(field->SelectionAnchor(), std::size_t{2});
  LUME_CHECK(field->GetSelection().IsCollapsed());
  LUME_CHECK_EQ(field->Preedit(), "");

  // UTF-8 preedit and a reversed selection: the whole selected range is
  // replaced by the multi-byte composition and the caret lands after it.
  field->SetText("a\xC3\xA9z");
  field->SetSelection(3, 1);
  field->SetPreedit("\xE4\xBD\xA0");
  field->CommitPreedit();
  LUME_CHECK_EQ(field->Text(), "a\xE4\xBD\xA0z");
  LUME_CHECK_EQ(field->Cursor(), std::size_t{4});
  tree.Unmount();
}

LUME_TEST(preedit_key_events_drive_composition) {
  const FieldFixture fixture = MakeField();
  const auto& field = fixture.field;
  lume::WidgetTree tree;
  tree.Mount(fixture.root);
  fixture.root->Layout(300.0F, 44.0F);
  int changed = 0;
  std::string last;
  field->SetOnChanged(MakeCountingCallback(changed, last));
  field->RequestFocus();

  // kPreedit updates the composition without touching the text.
  LUME_CHECK(tree.DispatchKey(MakePreedit("ni")));
  LUME_CHECK_EQ(field->Preedit(), "ni");
  LUME_CHECK_EQ(field->Text(), "");
  LUME_CHECK(tree.DispatchKey(MakePreedit("nih")));
  LUME_CHECK_EQ(field->Preedit(), "nih");
  LUME_CHECK_EQ(field->Text(), "");
  LUME_CHECK_EQ(changed, 0);

  // A commit carrying the final text replaces the composition and inserts it.
  LUME_CHECK(tree.DispatchKey(MakeCommit("\xE4\xBD\xA0")));
  LUME_CHECK_EQ(field->Text(), "\xE4\xBD\xA0");
  LUME_CHECK_EQ(field->Preedit(), "");
  LUME_CHECK_EQ(field->Cursor(), std::size_t{3});
  LUME_CHECK_EQ(changed, 1);
  LUME_CHECK_EQ(last, "\xE4\xBD\xA0");

  // A commit with no payload commits the preedit already reported by kPreedit.
  LUME_CHECK(tree.DispatchKey(MakePreedit("hao")));
  LUME_CHECK_EQ(field->Preedit(), "hao");
  LUME_CHECK(tree.DispatchKey(MakeCommit("")));
  LUME_CHECK_EQ(field->Text(), "\xE4\xBD\xA0hao");
  LUME_CHECK_EQ(field->Preedit(), "");
  LUME_CHECK_EQ(field->Cursor(), std::size_t{6});
  LUME_CHECK_EQ(changed, 2);
  LUME_CHECK_EQ(last, "\xE4\xBD\xA0hao");

  // An empty preedit update cancels the composition.
  LUME_CHECK(tree.DispatchKey(MakePreedit("zz")));
  LUME_CHECK_EQ(field->Preedit(), "zz");
  LUME_CHECK(tree.DispatchKey(MakePreedit("")));
  LUME_CHECK_EQ(field->Preedit(), "");
  LUME_CHECK_EQ(field->Text(), "\xE4\xBD\xA0hao");
  LUME_CHECK_EQ(changed, 2);

  // Composition at a mid-text caret inserts there on commit.
  field->SetText("ab");
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kLeft)));
  LUME_CHECK(tree.DispatchKey(MakePreedit("mid")));
  LUME_CHECK_EQ(field->Preedit(), "mid");
  LUME_CHECK_EQ(field->Text(), "ab");
  LUME_CHECK(tree.DispatchKey(MakeCommit("")));
  LUME_CHECK_EQ(field->Text(), "amidb");
  LUME_CHECK_EQ(field->Cursor(), std::size_t{4});
  LUME_CHECK_EQ(changed, 4);

  // Non-preedit key releases are still ignored.
  lume::KeyEvent release;
  release.action = lume::KeyAction::kUp;
  release.code = lume::KeyCode::kA;
  LUME_CHECK(!tree.DispatchKey(release));
  tree.Unmount();
}

LUME_TEST(preedit_is_included_in_horizontal_scroll) {
  const FieldFixture fixture = MakeField(200.0F, 44.0F);
  const auto& field = fixture.field;
  lume::WidgetTree tree;
  tree.Mount(fixture.root);
  fixture.root->Layout(200.0F, 44.0F);
  field->SetText(kLongText);
  field->RequestFocus();
  const lume::Rect content = field->ContentBounds();
  const float text_end_scroll = field->ScrollOffset();
  LUME_CHECK(text_end_scroll > 0.005F);
  LUME_CHECK(Near(field->CaretX(), content.right));
  const float text_end_caret = field->CaretX();

  // A long composition at the end widens the scrollable content: the offset
  // grows so the caret after the preedit stays inside the inner bounds.
  field->SetPreedit(kLongPreedit);
  const float preedit_scroll = field->ScrollOffset();
  LUME_CHECK(preedit_scroll > text_end_scroll + 0.5F);
  LUME_CHECK(field->CaretX() >= content.left);
  LUME_CHECK(field->CaretX() <= content.right + 0.01F);
  LUME_CHECK_EQ(field->Text(), kLongText);
  LUME_CHECK_EQ(field->Preedit(), kLongPreedit);
  LUME_CHECK_EQ(field->Cursor(), std::size_t{36});

  // The painted composition is shifted with the text and clipped to the inner
  // bounds like the committed text and caret.
  lume::Frame frame;
  PaintTreeInto(frame, *fixture.root);
  const lume::RenderCommand* composition = FindText(frame, kLongPreedit);
  LUME_CHECK(composition != nullptr);
  if (composition != nullptr) {
    LUME_CHECK(composition->color == lume::Rgba8::FromColor(lume::Color::FromRgba8(140, 190, 255)));
    LUME_CHECK(composition->rect.left <= field->CaretX());
    LUME_CHECK(composition->rect.left < content.right);
  }
  const lume::Rgba8 caret_color = lume::Rgba8::FromColor(lume::Color::FromRgba8(88, 166, 255));
  bool caret_found = false;
  for (const lume::RenderCommand& command : frame.commands) {
    if (command.type == lume::RenderCommandType::kRect && command.color == caret_color &&
        Near(command.rect.Width(), 1.5F)) {
      caret_found = true;
      LUME_CHECK(Near(command.rect.left, field->CaretX()));
      LUME_CHECK(command.rect.left >= content.left - 0.01F);
      LUME_CHECK(command.rect.left <= content.right + 0.01F);
    }
  }
  LUME_CHECK(caret_found);

  // Cancelling the composition restores the text-only scroll and caret.
  field->ClearPreedit();
  LUME_CHECK(Near(field->ScrollOffset(), text_end_scroll));
  LUME_CHECK(Near(field->CaretX(), text_end_caret));
  LUME_CHECK_EQ(field->Text(), kLongText);

  // With empty text, a long composition alone scrolls and commits into the
  // field without losing the end-of-text caret.
  field->SetText("");
  LUME_CHECK_EQ(field->ScrollOffset(), 0.0F);
  field->SetPreedit(kLongPreedit);
  LUME_CHECK(field->ScrollOffset() > 0.5F);
  LUME_CHECK(field->CaretX() >= content.left);
  LUME_CHECK(field->CaretX() <= content.right + 0.01F);
  int changed = 0;
  std::string last;
  field->SetOnChanged(MakeCountingCallback(changed, last));
  field->CommitPreedit();
  LUME_CHECK_EQ(field->Text(), kLongPreedit);
  LUME_CHECK_EQ(field->Cursor(), std::size_t{26});
  LUME_CHECK_EQ(field->Preedit(), "");
  LUME_CHECK_EQ(changed, 1);
  LUME_CHECK_EQ(last, kLongPreedit);
  LUME_CHECK(field->ScrollOffset() > 0.5F);
  LUME_CHECK(field->CaretX() >= content.left);
  LUME_CHECK(field->CaretX() <= content.right + 0.01F);
  tree.Unmount();
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
