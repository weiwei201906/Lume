module;

#include <algorithm>

module lume.widget.text_field;

import std;
import lume.core;
import lume.render;
import lume.text;
import lume.widget;

namespace lume {
namespace {

void AppendUtf8(std::string& text, char32_t character) {
  if (character < 0x80) {
    text.push_back(static_cast<char>(character));
  } else if (character < 0x800) {
    text.push_back(static_cast<char>(0xC0 | (character >> 6)));
    text.push_back(static_cast<char>(0x80 | (character & 0x3F)));
  } else if (character < 0x10000) {
    text.push_back(static_cast<char>(0xE0 | (character >> 12)));
    text.push_back(static_cast<char>(0x80 | ((character >> 6) & 0x3F)));
    text.push_back(static_cast<char>(0x80 | (character & 0x3F)));
  } else {
    text.push_back(static_cast<char>(0xF0 | (character >> 18)));
    text.push_back(static_cast<char>(0x80 | ((character >> 12) & 0x3F)));
    text.push_back(static_cast<char>(0x80 | ((character >> 6) & 0x3F)));
    text.push_back(static_cast<char>(0x80 | (character & 0x3F)));
  }
}

auto IsContinuation(char byte) -> bool {
  return (static_cast<unsigned char>(byte) & 0xC0) == 0x80;
}

auto PreviousBoundary(const std::string& text, std::size_t position) -> std::size_t {
  if (position == 0) {
    return 0;
  }
  --position;
  while (position > 0 && IsContinuation(text[position])) {
    --position;
  }
  return position;
}

auto NextBoundary(const std::string& text, std::size_t position) -> std::size_t {
  if (position >= text.size()) {
    return text.size();
  }
  ++position;
  while (position < text.size() && IsContinuation(text[position])) {
    ++position;
  }
  return position;
}

}  // namespace

TextField::TextField(std::string placeholder, float font_size)
    : placeholder_(std::move(placeholder)), font_size_(font_size) {
  SetHeight(44.0F);
  SetPadding(12.0F);
  SetBackground(Color::FromRgba8(26, 29, 37));
  SetFocusable(true);
}

auto TextField::SetText(std::string text) -> TextField& {
  text_ = std::move(text);
  cursor_ = text_.size();
  MarkNeedsLayout();
  NotifyChanged();
  return *this;
}

auto TextField::SetPlaceholder(std::string placeholder) -> TextField& {
  placeholder_ = std::move(placeholder);
  MarkNeedsLayout();
  return *this;
}

auto TextField::SetOnChanged(std::function<void(std::string_view)> callback) -> TextField& {
  on_changed_ = std::move(callback);
  return *this;
}

auto TextField::SetOnSubmit(std::function<void(std::string_view)> callback) -> TextField& {
  on_submit_ = std::move(callback);
  return *this;
}

auto TextField::OnPointerEvent(const PointerEvent& event) -> bool {
  const Point point{event.x, event.y};
  if (event.action == PointerAction::kDown && Bounds().Contains(point)) {
    RequestFocus();
    if (cursor_ != text_.size()) {
      cursor_ = text_.size();
      MarkPaintDirty();
    }
    return true;
  }
  if (event.action == PointerAction::kUp) {
    // The field captured the pointer on down; consume up even when it lands
    // outside so an ancestor does not turn the gesture into its own click.
    return true;
  }
  return false;
}

auto TextField::OnKeyEvent(const KeyEvent& event) -> bool {
  if (event.action == KeyAction::kChar) {
    if (event.character >= 32) {
      InsertCharacter(event.character);
      return true;
    }
    return false;
  }
  if (event.action != KeyAction::kDown) {
    return false;
  }

  switch (event.code) {
    case KeyCode::kBackspace:
      if (cursor_ > 0) {
        const std::size_t previous = PreviousBoundary(text_, cursor_);
        text_.erase(previous, cursor_ - previous);
        cursor_ = previous;
        MarkNeedsLayout();
        NotifyChanged();
      }
      return true;
    case KeyCode::kDelete:
      if (cursor_ < text_.size()) {
        const std::size_t next = NextBoundary(text_, cursor_);
        text_.erase(cursor_, next - cursor_);
        MarkNeedsLayout();
        NotifyChanged();
      }
      return true;
    case KeyCode::kLeft: {
      const std::size_t previous = PreviousBoundary(text_, cursor_);
      if (previous != cursor_) {
        cursor_ = previous;
        MarkPaintDirty();
      }
      return true;
    }
    case KeyCode::kRight: {
      const std::size_t next = NextBoundary(text_, cursor_);
      if (next != cursor_) {
        cursor_ = next;
        MarkPaintDirty();
      }
      return true;
    }
    case KeyCode::kEnter:
      if (on_submit_) {
        on_submit_(text_);
      }
      return true;
    case KeyCode::kEscape:
      ClearFocus();
      return true;
    default:
      return false;
  }
}

void TextField::InsertCharacter(char32_t character) {
  std::string encoded;
  AppendUtf8(encoded, character);
  text_.insert(cursor_, encoded);
  cursor_ += encoded.size();
  MarkNeedsLayout();
  NotifyChanged();
}

void TextField::NotifyChanged() {
  cached_cursor_ = std::numeric_limits<std::size_t>::max();
  if (on_changed_) {
    on_changed_(text_);
  }
}

void TextField::Paint(PaintContext& context) const {
  const bool focused = Widget::IsFocused(this);
  Color background = Background();
  background.alpha *= Opacity();
  context.DrawRRect(Bounds(), background, 8.0F);
  if (focused) {
    context.DrawRect({Bounds().left, Bounds().bottom - 2.0F, Bounds().right, Bounds().bottom},
                     Color::FromRgba8(88, 166, 255));
  }

  const float text_x = Bounds().left + 12.0F;
  const std::string_view shown = text_.empty() ? std::string_view{placeholder_} : text_;
  const TextMetrics text_metrics = FontMetrics::Instance().Measure(shown, font_size_);
  const float text_y = Bounds().top + CenteredTextBaseline(text_metrics, Bounds().Height());
  const Color color =
      text_.empty() ? Color::FromRgba8(110, 118, 132) : Color::FromRgba8(235, 238, 245);
  context.DrawText(shown, {text_x, text_y}, font_size_, color);

  if (focused) {
    if (cached_cursor_ != cursor_) {
      const std::string_view prefix = std::string_view{text_}.substr(0, cursor_);
      cached_caret_width_ = FontMetrics::Instance().Measure(prefix, font_size_).width;
      cached_cursor_ = cursor_;
    }
    const float caret_x = text_x + cached_caret_width_;
    context.DrawRect({caret_x, Bounds().top + 10.0F, caret_x + 1.5F, Bounds().bottom - 10.0F},
                     Color::FromRgba8(88, 166, 255));
  }
}

}  // namespace lume
