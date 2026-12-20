// TextField horizontal scrolling (#71): long text and the caret are shifted so
// the caret stays inside the inner field bounds, Backspace and arrow keys
// adjust the offset, paint is clipped to the inner bounds with the text origin
// shifted left, and font size or width changes re-clamp the offset.
#include "test_support.h"

import std;
import lume;

namespace {

constexpr const char* kLongText = "abcdefghijklmnopqrstuvwxyz0123456789";

auto MakeKey(lume::KeyCode code) -> lume::KeyEvent {
  lume::KeyEvent event;
  event.action = lume::KeyAction::kDown;
  event.code = code;
  return event;
}

auto Near(float actual, float expected) -> bool {
  return std::abs(actual - expected) <= 0.01F;
}

auto Inside(const lume::TextField& field, const lume::Rect& content) -> bool {
  const float caret = field.CaretX();
  return caret >= content.left - 0.01F && caret <= content.right + 0.01F;
}

struct FieldFixture {
  std::shared_ptr<lume::Column> root;
  std::shared_ptr<lume::TextField> field;
};

auto MakeField(float width = 200.0F, float height = 44.0F) -> FieldFixture {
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

LUME_TEST(long_text_scrolls_to_keep_the_caret_visible_at_the_end) {
  const FieldFixture fixture = MakeField();
  const auto& field = fixture.field;
  lume::WidgetTree tree;
  tree.Mount(fixture.root);
  fixture.root->Layout(200.0F, 44.0F);
  field->SetText(kLongText);
  field->RequestFocus();
  const lume::Rect content = field->ContentBounds();
  LUME_CHECK_EQ(content.left, 12.0F);
  LUME_CHECK_EQ(content.right, 188.0F);
  LUME_CHECK_EQ(content.Width(), 176.0F);

  // SetText puts the caret at the end; the content is wider than the field, so
  // the offset is positive and the caret lands on the right inner edge.
  const float end_scroll = field->ScrollOffset();
  LUME_CHECK(end_scroll > 0.005F);
  LUME_CHECK(Inside(*field, content));
  LUME_CHECK(Near(field->CaretX(), content.right));
  LUME_CHECK_EQ(field->Cursor(), std::size_t{36});

  // Clicking the right inner edge while scrolled resolves to the text end;
  // clicking the left inner edge resolves to a boundary near the scroll offset,
  // never before it.
  LUME_CHECK_EQ(field->CursorAtX(content.right), std::size_t{36});
  const std::size_t left_index = field->CursorAtX(content.left);
  LUME_CHECK(left_index > 0);
  LUME_CHECK(left_index < 36);

  // Walking the caret left with the arrow keys scrolls back so the caret stays
  // visible at every step and reaches offset zero at the text start.
  float previous_scroll = end_scroll;
  for (int step = 0; step < 36; ++step) {
    LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kLeft)));
    LUME_CHECK(Inside(*field, content));
    LUME_CHECK(field->ScrollOffset() <= previous_scroll + 0.01F);
    previous_scroll = field->ScrollOffset();
  }
  LUME_CHECK_EQ(field->Cursor(), std::size_t{0});
  LUME_CHECK_EQ(field->ScrollOffset(), 0.0F);
  LUME_CHECK(Near(field->CaretX(), content.left));

  // Walking right again scrolls the other way; when the caret passes the right
  // inner edge the text shifts left until the caret is visible.
  for (int step = 0; step < 36; ++step) {
    LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kRight)));
    LUME_CHECK(Inside(*field, content));
  }
  LUME_CHECK_EQ(field->Cursor(), std::size_t{36});
  LUME_CHECK(Near(field->ScrollOffset(), end_scroll));
  LUME_CHECK(Near(field->CaretX(), content.right));

  // The offset is clamped to the content; there is no empty tail when the
  // caret cannot go further right.
  LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kRight)));
  LUME_CHECK_EQ(field->ScrollOffset(), end_scroll);
  tree.Unmount();
}

LUME_TEST(backspace_and_caret_moves_adjust_and_reclamp_scroll) {
  const FieldFixture fixture = MakeField();
  const auto& field = fixture.field;
  lume::WidgetTree tree;
  tree.Mount(fixture.root);
  fixture.root->Layout(200.0F, 44.0F);
  field->SetText(kLongText);
  field->RequestFocus();
  const lume::Rect content = field->ContentBounds();
  const float end_scroll = field->ScrollOffset();
  LUME_CHECK(end_scroll > 0.005F);
  LUME_CHECK(Near(field->CaretX(), content.right));

  // Shortening the text at the end shrinks the content, so the offset is
  // re-clamped and the caret remains at the right inner edge.
  for (int step = 0; step < 5; ++step) {
    LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kBackspace)));
  }
  LUME_CHECK_EQ(field->Text().size(), std::size_t{31});
  LUME_CHECK_EQ(field->Cursor(), std::size_t{31});
  const float shrunk_scroll = field->ScrollOffset();
  LUME_CHECK(shrunk_scroll > 0.005F);
  LUME_CHECK(shrunk_scroll < end_scroll);
  LUME_CHECK(Inside(*field, content));
  LUME_CHECK(Near(field->CaretX(), content.right));

  // Deleting the rest of the visible overflow clamps the scroll back to zero.
  for (int step = 0; step < 20; ++step) {
    LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kBackspace)));
  }
  LUME_CHECK_EQ(field->Text().size(), std::size_t{11});
  LUME_CHECK_EQ(field->Cursor(), std::size_t{11});
  LUME_CHECK_EQ(field->ScrollOffset(), 0.0F);
  LUME_CHECK(Inside(*field, content));
  LUME_CHECK(field->CaretX() < content.right);

  // A short field-width text never scrolls: the caret sits at the text origin
  // plus the measured prefix, and the offset stays zero for every cursor move.
  for (int step = 0; step < 11; ++step) {
    LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kLeft)));
    LUME_CHECK_EQ(field->ScrollOffset(), 0.0F);
    LUME_CHECK(Inside(*field, content));
  }
  LUME_CHECK(Near(field->CaretX(), content.left));
  for (int step = 0; step < 11; ++step) {
    LUME_CHECK(tree.DispatchKey(MakeKey(lume::KeyCode::kRight)));
    LUME_CHECK_EQ(field->ScrollOffset(), 0.0F);
    LUME_CHECK(Inside(*field, content));
  }
  LUME_CHECK_EQ(field->Cursor(), std::size_t{11});

  // Text that fits when set before layout starts at offset zero once laid out.
  auto fresh = std::make_shared<lume::TextField>("");
  fresh->SetText(kLongText);
  lume::WidgetTree fresh_tree;
  auto fresh_root = std::make_shared<lume::Column>();
  fresh_root->SetWidth(200.0F);
  fresh_root->SetHeight(44.0F);
  fresh_root->AddChild(fresh);
  fresh_tree.Mount(fresh_root);
  fresh_root->Layout(200.0F, 44.0F);
  LUME_CHECK(fresh->ScrollOffset() > 0.005F);
  LUME_CHECK(Near(fresh->CaretX(), fresh->ContentBounds().right));
  fresh_tree.Unmount();
  tree.Unmount();
}

LUME_TEST(long_text_paint_is_clipped_and_shifted_inside_the_field) {
  const FieldFixture fixture = MakeField();
  const auto& field = fixture.field;
  lume::WidgetTree tree;
  tree.Mount(fixture.root);
  fixture.root->Layout(200.0F, 44.0F);
  field->SetText(kLongText);
  field->RequestFocus();
  const lume::Rect content = field->ContentBounds();
  const float scroll = field->ScrollOffset();
  LUME_CHECK(scroll > 0.005F);

  lume::Frame frame;
  PaintTreeInto(frame, *fixture.root);
  LUME_CHECK_EQ(frame.dropped_commands, std::size_t{0});
  LUME_CHECK_EQ(frame.dropped_text_bytes, std::size_t{0});

  // The text paints with its origin shifted left by the scroll offset, so the
  // tail of the string ends at the caret on the right inner edge.
  const lume::RenderCommand* text = FindText(frame, kLongText);
  LUME_CHECK(text != nullptr);
  if (text != nullptr) {
    LUME_CHECK(Near(text->rect.left, field->Bounds().left + 12.0F - scroll));
    LUME_CHECK(text->rect.left < content.left);
  }

  // The clip command brackets the scrolling paints and equals the inner bounds;
  // Save / Restore stay balanced around it.
  std::size_t save_index = frame.commands.size();
  std::size_t clip_index = frame.commands.size();
  std::size_t restore_index = 0;
  std::size_t caret_index = 0;
  for (std::size_t index = 0; index < frame.commands.size(); ++index) {
    const lume::RenderCommand& command = frame.commands.at(index);
    if (command.type == lume::RenderCommandType::kSave && save_index == frame.commands.size()) {
      save_index = index;
    }
    if (command.type == lume::RenderCommandType::kClipRect && clip_index == frame.commands.size()) {
      clip_index = index;
      LUME_CHECK(command.rect == content);
    }
    if (command.type == lume::RenderCommandType::kRestore) {
      restore_index = index;
    }
    // The caret is the only 1.5px-wide accent rect.
    if (command.type == lume::RenderCommandType::kRect &&
        command.color == lume::Rgba8::FromColor(lume::Color::FromRgba8(88, 166, 255)) &&
        Near(command.rect.Width(), 1.5F)) {
      caret_index = index;
      LUME_CHECK(Near(command.rect.left, field->CaretX()));
      LUME_CHECK(command.rect.left >= content.left - 0.01F);
      LUME_CHECK(command.rect.left <= content.right + 0.01F);
    }
  }
  LUME_CHECK(save_index < clip_index);
  LUME_CHECK(clip_index < restore_index);
  LUME_CHECK(restore_index + 1 == frame.commands.size());
  LUME_CHECK(caret_index > clip_index);
  LUME_CHECK(caret_index < restore_index);

  // The opaque field background still paints outside the text clip, before it.
  const lume::Rgba8 background = lume::Rgba8::FromColor(lume::Color::FromRgba8(26, 29, 37));
  bool background_before_clip = false;
  for (std::size_t index = 0; index < clip_index; ++index) {
    const lume::RenderCommand& command = frame.commands.at(index);
    if (command.type == lume::RenderCommandType::kRRect && command.color == background) {
      background_before_clip = true;
    }
  }
  LUME_CHECK(background_before_clip);
  tree.Unmount();
}

LUME_TEST(font_size_and_field_width_changes_reclamp_scroll) {
  const FieldFixture fixture = MakeField();
  const auto& field = fixture.field;
  lume::WidgetTree tree;
  tree.Mount(fixture.root);
  fixture.root->Layout(200.0F, 44.0F);
  field->SetText(kLongText);
  field->RequestFocus();
  const float base_scroll = field->ScrollOffset();
  LUME_CHECK(base_scroll > 0.005F);

  // A larger font widens the content; the offset grows so the caret stays on
  // the right inner edge.
  field->SetFontSize(28.0F);
  const lume::Rect content = field->ContentBounds();
  const float grew_scroll = field->ScrollOffset();
  LUME_CHECK(grew_scroll > base_scroll);
  LUME_CHECK(Inside(*field, content));
  LUME_CHECK(Near(field->CaretX(), content.right));

  // Narrowing the field shrinks the visible width while the content is
  // unchanged: the offset is re-clamped to content_width - visible_width and the
  // caret stays visible on the new right edge.
  const float wide_scroll = field->ScrollOffset();
  const float content_width = wide_scroll + content.Width();
  field->SetWidth(120.0F);
  fixture.root->Layout(200.0F, 44.0F);
  const lume::Rect narrow = field->ContentBounds();
  LUME_CHECK_EQ(narrow.Width(), 96.0F);
  LUME_CHECK_EQ(narrow.right, 108.0F);
  LUME_CHECK(Near(field->ScrollOffset(), content_width - narrow.Width()));
  LUME_CHECK(Inside(*field, narrow));
  LUME_CHECK(Near(field->CaretX(), narrow.right));

  // Restoring the width restores the previous offset and keeps the caret at
  // the right edge.
  field->SetWidth(200.0F);
  fixture.root->Layout(200.0F, 44.0F);
  LUME_CHECK(Near(field->ScrollOffset(), wide_scroll));
  LUME_CHECK(Near(field->CaretX(), content.right));
  tree.Unmount();
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
