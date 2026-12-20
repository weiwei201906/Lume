module;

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
  // The change callback can remove this field from the tree and drop the last
  // external reference, so pin the object for the duration of the call.
  [[maybe_unused]] const auto self = weak_from_this().lock();
  // Programmatic text changes always notify on_changed (even when the string
  // is unchanged) so existing callback semantics are preserved. The dirty
  // marks are only raised when the text or caret actually move.
  const bool text_changed = text_ != text;
  const bool cursor_moved = cursor_ != text.size();
  text_ = std::move(text);
  cursor_ = text_.size();
  if (text_changed) {
    MarkNeedsLayout();
  } else if (cursor_moved) {
    MarkPaintDirty();
  }
  NotifyChanged();
  return *this;
}

auto TextField::SetPlaceholder(std::string placeholder) -> TextField& {
  if (placeholder_ == placeholder) {
    return *this;
  }
  placeholder_ = std::move(placeholder);
  MarkNeedsLayout();
  return *this;
}

auto TextField::SetFontSize(float font_size) -> TextField& {
  if (font_size == font_size_) {
    return *this;
  }
  font_size_ = font_size;
  // The caret width cache is keyed by cursor position only; a font change
  // must force it to be measured again.
  cached_cursor_ = std::numeric_limits<std::size_t>::max();
  MarkPaintDirty();
  return *this;
}

void TextField::UpdateFrom(const Widget& next) {
  const auto& source = static_cast<const TextField&>(next);
  Widget::UpdateFrom(source);
  SetPlaceholder(source.placeholder_);
  SetFontSize(source.font_size_);
  SetOnChanged(source.on_changed_);
  SetOnSubmit(source.on_submit_);
  if (source.configured_text_ != configured_text_) {
    configured_text_ = source.configured_text_;
    SetText(source.configured_text_);
  }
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
  // Pin this while focus transfer runs; a focus hook may remove the field.
  [[maybe_unused]] const auto self = weak_from_this().lock();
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
  // Editing callbacks may remove or replace the field. Pin it for the call and
  // never touch members after a callback has run.
  [[maybe_unused]] const auto self = weak_from_this().lock();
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
    case KeyCode::kEnter: {
      // Snapshot the callback so it may replace itself or destroy the field.
      auto submit = on_submit_;
      if (submit) {
        // The callback may call SetText, which replaces text_ and invalidates
        // any view into it. Pass a view of an owned snapshot and touch no
        // member after the callback returns.
        std::string snapshot = text_;
        submit(snapshot);
      }
      return true;
    }
    case KeyCode::kEscape:
      // Tree-aware: clear only this field's focus.
      ReleaseFocus();
      return true;
    default:
      return false;
  }
}

void TextField::InsertCharacter(char32_t character) {
  [[maybe_unused]] const auto self = weak_from_this().lock();
  std::string encoded;
  AppendUtf8(encoded, character);
  text_.insert(cursor_, encoded);
  cursor_ += encoded.size();
  MarkNeedsLayout();
  NotifyChanged();
}

void TextField::NotifyChanged() {
  // Snapshot the callback before invoking it: it may call SetOnChanged, edit
  // the field re-entrantly through SetText, or remove/destroy it. The callback
  // receives a view into an owned copy of text_, because SetText replaces
  // text_ and would invalidate a view into the member. No member is touched
  // after the callback returns.
  [[maybe_unused]] const auto self = weak_from_this().lock();
  cached_cursor_ = std::numeric_limits<std::size_t>::max();
  auto callback = on_changed_;
  if (callback) {
    std::string snapshot = text_;
    callback(snapshot);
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

auto TextField::Build(Widget::Options options) -> std::shared_ptr<TextField> {
  auto widget = std::make_shared<TextField>(options.placeholder.value_or(""),
                                            options.font_size.value_or(16.0F));
  widget->Apply(options);
  if (options.text.has_value()) {
    widget->configured_text_ = *options.text;
    widget->SetText(*options.text);
  }
  if (options.on_changed.has_value()) {
    widget->SetOnChanged(*options.on_changed);
  }
  if (options.on_submit.has_value()) {
    widget->SetOnSubmit(*options.on_submit);
  }
  for (const auto& child : options.children) {
    widget->AddChild(child);
  }
  return widget;
}

}  // namespace lume
