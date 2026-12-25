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

// Clamps a byte offset to the text and snaps it down to a code point boundary.
auto ClampBoundary(const std::string& text, std::size_t position) -> std::size_t {
  if (position >= text.size()) {
    return text.size();
  }
  while (position > 0 && IsContinuation(text[position])) {
    --position;
  }
  return position;
}

// Horizontal inset of the field's inner text area. The vertical extent is the
// full field so the caret and tall glyphs stay inside the rounded background.
constexpr float kContentInset = 12.0F;
// Vertical inset of the caret and selection highlight inside the field.
constexpr float kCaretInset = 10.0F;
constexpr float kSelectionInset = 8.0F;

}  // namespace

TextField::TextField(std::string placeholder, float font_size)
    : placeholder_(std::move(placeholder)), font_size_(font_size) {
  SetHeight(44.0F);
  SetPadding(12.0F);
  SetBackground(Color::FromRgba8(26, 29, 37));
  SetFocusable(true);
  SetSemanticRole(SemanticRole::kTextField);
}

auto TextField::SetText(std::string text) -> TextField& {
  // The change callback can remove this field from the tree and drop the last
  // external reference, so pin the object for the duration of the call.
  [[maybe_unused]] const auto self = weak_from_this().lock();
  // Programmatic text changes always notify on_changed (even when the string
  // is unchanged) so existing callback semantics are preserved. The dirty
  // marks are only raised when the text, caret, selection, or preedit actually
  // change. SetText resets the caret and selection to the end of the new text.
  const bool text_changed = text_ != text;
  const bool cursor_moved = cursor_ != text.size();
  const bool selection_changed = selection_anchor_ != text.size();
  const bool had_preedit = !preedit_.empty();
  text_ = std::move(text);
  cursor_ = text_.size();
  selection_anchor_ = cursor_;
  preedit_.clear();
  if (text_changed) {
    MarkNeedsLayout();
  } else if (cursor_moved || selection_changed || had_preedit) {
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
  // Callbacks are deliberately not copied here: a callback set on the fresh
  // shell may capture that shell's `this`, which dies with the build. OnUpdate()
  // adopts declarative Build() callbacks; imperative ones stay with the
  // retained field.
  if (source.configured_text_ != configured_text_) {
    configured_text_ = source.configured_text_;
    SetText(source.configured_text_);
  }
}

void TextField::OnUpdate(const Widget& next) {
  const auto& source = static_cast<const TextField&>(next);
  Widget::OnUpdate(source);
  if (source.on_changed_configured_) {
    on_changed_ = source.on_changed_;
    on_changed_configured_ = true;
  } else if (on_changed_configured_) {
    on_changed_ = nullptr;
    on_changed_configured_ = false;
  }
  if (source.on_submit_configured_) {
    on_submit_ = source.on_submit_;
    on_submit_configured_ = true;
  } else if (on_submit_configured_) {
    on_submit_ = nullptr;
    on_submit_configured_ = false;
  }
}

auto TextField::TypeId() const noexcept -> const void* {
  return TypeTag<TextField>();
}

auto TextField::SetOnChanged(std::function<void(std::string_view)> callback) -> TextField& {
  on_changed_ = std::move(callback);
  on_changed_configured_ = false;
  return *this;
}

auto TextField::SetOnSubmit(std::function<void(std::string_view)> callback) -> TextField& {
  on_submit_ = std::move(callback);
  on_submit_configured_ = false;
  return *this;
}

auto TextField::HasSelection() const noexcept -> bool {
  return selection_anchor_ != cursor_;
}

auto TextField::SelectionStart() const noexcept -> std::size_t {
  return std::min(selection_anchor_, cursor_);
}

auto TextField::SelectionEnd() const noexcept -> std::size_t {
  return std::max(selection_anchor_, cursor_);
}

auto TextField::GetSelection() const noexcept -> TextSelection {
  return TextSelection{SelectionStart(), SelectionEnd()};
}

auto TextField::SetSelection(std::size_t start, std::size_t end) -> TextField& {
  start = ClampBoundary(text_, start);
  end = ClampBoundary(text_, end);
  if (start > end) {
    std::swap(start, end);
  }
  const bool changed = selection_anchor_ != start || cursor_ != end || !preedit_.empty();
  selection_anchor_ = start;
  cursor_ = end;
  preedit_.clear();
  if (changed) {
    MarkPaintDirty();
  }
  UpdateScroll();
  return *this;
}

auto TextField::SelectAll() -> TextField& {
  return SetSelection(0, text_.size());
}

auto TextField::ClearSelection() -> TextField& {
  const bool changed = HasSelection() || !preedit_.empty();
  selection_anchor_ = cursor_;
  preedit_.clear();
  if (changed) {
    MarkPaintDirty();
  }
  UpdateScroll();
  return *this;
}

auto TextField::SetPreedit(std::string text) -> TextField& {
  if (preedit_ == text) {
    return *this;
  }
  preedit_ = std::move(text);
  MarkPaintDirty();
  UpdateScroll();
  return *this;
}

auto TextField::ClearPreedit() -> TextField& {
  if (preedit_.empty()) {
    return *this;
  }
  preedit_.clear();
  MarkPaintDirty();
  UpdateScroll();
  return *this;
}

auto TextField::CommitPreedit() -> TextField& {
  if (preedit_.empty()) {
    return *this;
  }
  // The change callback may remove the field and drop the last external
  // reference; pin it, and touch no member after the callback runs.
  [[maybe_unused]] const auto self = weak_from_this().lock();
  std::string committed = std::move(preedit_);
  preedit_.clear();
  // A commit replaces the current selection (or inserts at the collapsed
  // caret) and leaves the caret after the committed text.
  const std::size_t start = SelectionStart();
  const std::size_t end = SelectionEnd();
  text_.replace(start, end - start, committed);
  cursor_ = start + committed.size();
  selection_anchor_ = cursor_;
  MarkNeedsLayout();
  NotifyChanged();
  return *this;
}

auto TextField::ContentBounds() const noexcept -> Rect {
  const Rect& bounds = Bounds();
  return Rect::FromLtrb(bounds.left + kContentInset, bounds.top, bounds.right - kContentInset,
                        bounds.bottom);
}

auto TextField::CaretLocalX() const -> float {
  if (cached_cursor_ != cursor_) {
    const std::string_view prefix = std::string_view{text_}.substr(0, cursor_);
    cached_caret_width_ = FontMetrics::Instance().Measure(prefix, font_size_).width;
    cached_cursor_ = cursor_;
  }
  float width = cached_caret_width_;
  if (!preedit_.empty()) {
    width += FontMetrics::Instance().Measure(preedit_, font_size_).width;
  }
  return width;
}

auto TextField::ContentWidth() const -> float {
  float width = FontMetrics::Instance().Measure(text_, font_size_).width;
  if (!preedit_.empty()) {
    width += FontMetrics::Instance().Measure(preedit_, font_size_).width;
  }
  return width;
}

void TextField::UpdateScroll() const {
  const float visible = std::max(0.0F, ContentBounds().Width());
  if (visible <= 0.0F) {
    scroll_offset_ = 0.0F;
    return;
  }
  const float caret = CaretLocalX();
  if (caret < scroll_offset_) {
    scroll_offset_ = caret;
  } else if (caret > scroll_offset_ + visible) {
    scroll_offset_ = caret - visible;
  }
  const float max_offset = std::max(0.0F, ContentWidth() - visible);
  scroll_offset_ = std::clamp(scroll_offset_, 0.0F, max_offset);
}

auto TextField::ScrollOffset() const -> float {
  UpdateScroll();
  return scroll_offset_;
}

auto TextField::CaretX() const -> float {
  UpdateScroll();
  return Bounds().left + kContentInset + CaretLocalX() - scroll_offset_;
}

auto TextField::CursorAtX(float x) const -> std::size_t {
  UpdateScroll();
  const float local = x - (Bounds().left + kContentInset) + scroll_offset_;
  if (local <= 0.0F || text_.empty()) {
    return 0;
  }
  const float total = FontMetrics::Instance().Measure(text_, font_size_).width;
  if (local >= total) {
    return text_.size();
  }
  // Pick the code point boundary whose prefix width is closest to the click.
  // Ties keep the earlier boundary.
  std::size_t best = 0;
  float best_distance = local;
  std::size_t position = 0;
  while (position < text_.size()) {
    position = NextBoundary(text_, position);
    const float width = FontMetrics::Instance()
                            .Measure(std::string_view{text_}.substr(0, position), font_size_)
                            .width;
    const float distance = std::abs(width - local);
    if (distance < best_distance) {
      best_distance = distance;
      best = position;
    }
  }
  return best;
}

void TextField::MoveCaret(std::size_t target, bool extend_selection) {
  // Without Shift the anchor follows the caret, which collapses any selection.
  // With Shift the anchor stays where the selection started; moving the caret
  // back over it collapses the selection but keeps the anchor for the next
  // Shift+arrow extension.
  const std::size_t next_anchor =
      extend_selection ? (HasSelection() ? selection_anchor_ : cursor_) : target;
  const bool changed = selection_anchor_ != next_anchor || cursor_ != target;
  selection_anchor_ = next_anchor;
  cursor_ = target;
  if (changed) {
    MarkPaintDirty();
  }
  UpdateScroll();
}

auto TextField::OnPointerEvent(const PointerEvent& event) -> bool {
  // Pin this while focus transfer and edit state updates run; a focus hook may
  // remove the field.
  [[maybe_unused]] const auto self = weak_from_this().lock();
  const Point point{event.x, event.y};
  if (event.action == PointerAction::kDown) {
    if (!Bounds().Contains(point)) {
      return false;
    }
    // One field tracks one selection drag at a time. A second pointer is
    // consumed without disturbing the first pointer's anchor.
    if (dragging_ && event.pointer_id != drag_pointer_id_) {
      return true;
    }
    RequestFocus();
    dragging_ = true;
    drag_pointer_id_ = event.pointer_id;
    // The press places the caret at the nearest character boundary and anchors
    // a new selection there; captured moves then extend it.
    const std::size_t index = CursorAtX(point.x);
    const bool changed = cursor_ != index || selection_anchor_ != index || !preedit_.empty();
    cursor_ = index;
    selection_anchor_ = index;
    preedit_.clear();
    if (changed) {
      MarkPaintDirty();
    }
    UpdateScroll();
    return true;
  }
  if (event.action == PointerAction::kMove) {
    if (!dragging_ || event.pointer_id != drag_pointer_id_) {
      return false;
    }
    // The tree routes captured moves even outside the field; CursorAtX clamps
    // to the nearest boundary so dragging past an edge selects to the end.
    const std::size_t index = CursorAtX(point.x);
    if (cursor_ != index) {
      cursor_ = index;
      MarkPaintDirty();
      UpdateScroll();
    }
    return true;
  }
  if (event.action == PointerAction::kUp) {
    if (dragging_ && event.pointer_id == drag_pointer_id_) {
      dragging_ = false;
      drag_pointer_id_ = 0;
    }
    // Consume up even outside the field so an ancestor does not turn the
    // gesture into its own click.
    return true;
  }
  return false;
}

void TextField::OnPointerCancel() {
  dragging_ = false;
  drag_pointer_id_ = 0;
}

void TextField::OnPointerCancel(const PointerEvent& event) {
  if (dragging_ && event.pointer_id != drag_pointer_id_) {
    return;
  }
  OnPointerCancel();
}

auto TextField::OnKeyEvent(const KeyEvent& event) -> bool {
  // Editing callbacks may remove or replace the field. Pin it for the call and
  // never touch members after a callback has run.
  [[maybe_unused]] const auto self = weak_from_this().lock();
  // IME composition updates and commits carry UTF-8 text. A commit event may
  // carry the final text directly; route it through the same state so a commit
  // replaces any in-progress preedit in one step.
  if (event.action == KeyAction::kPreedit) {
    SetPreedit(event.text);
    return true;
  }
  if (event.action == KeyAction::kCommit) {
    if (!event.text.empty()) {
      SetPreedit(event.text);
    }
    CommitPreedit();
    return true;
  }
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
  const bool extend_selection = event.modifiers.shift;

  switch (event.code) {
    case KeyCode::kBackspace: {
      if (HasSelection()) {
        const std::size_t start = SelectionStart();
        text_.erase(start, SelectionEnd() - start);
        cursor_ = start;
        selection_anchor_ = start;
        preedit_.clear();
        MarkNeedsLayout();
        NotifyChanged();
        return true;
      }
      if (cursor_ > 0) {
        const std::size_t previous = PreviousBoundary(text_, cursor_);
        text_.erase(previous, cursor_ - previous);
        cursor_ = previous;
        selection_anchor_ = previous;
        preedit_.clear();
        MarkNeedsLayout();
        NotifyChanged();
      }
      return true;
    }
    case KeyCode::kDelete: {
      if (HasSelection()) {
        const std::size_t start = SelectionStart();
        text_.erase(start, SelectionEnd() - start);
        cursor_ = start;
        selection_anchor_ = start;
        preedit_.clear();
        MarkNeedsLayout();
        NotifyChanged();
        return true;
      }
      if (cursor_ < text_.size()) {
        const std::size_t next = NextBoundary(text_, cursor_);
        text_.erase(cursor_, next - cursor_);
        selection_anchor_ = cursor_;
        preedit_.clear();
        MarkNeedsLayout();
        NotifyChanged();
      }
      return true;
    }
    case KeyCode::kLeft: {
      if (!extend_selection && HasSelection()) {
        MoveCaret(SelectionStart(), false);
      } else {
        MoveCaret(PreviousBoundary(text_, cursor_), extend_selection);
      }
      return true;
    }
    case KeyCode::kRight: {
      if (!extend_selection && HasSelection()) {
        MoveCaret(SelectionEnd(), false);
      } else {
        MoveCaret(NextBoundary(text_, cursor_), extend_selection);
      }
      return true;
    }
    case KeyCode::kA: {
      if (event.modifiers.ctrl) {
        SelectAll();
        return true;
      }
      return false;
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
  // Typing replaces a selection (or inserts at the collapsed caret) and clears
  // any pending composition.
  const std::size_t start = SelectionStart();
  const std::size_t end = SelectionEnd();
  text_.replace(start, end - start, encoded);
  cursor_ = start + encoded.size();
  selection_anchor_ = cursor_;
  preedit_.clear();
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
  // Text, caret, or selection changed; refresh horizontal scroll before the
  // callback so a nested ScrollOffset() read sees the new layout-independent
  // state and the next paint does not need a second pass.
  UpdateScroll();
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

  // Scroll so the caret (after any preedit) is inside the inner field bounds,
  // then clip everything that scrolls to those bounds.
  UpdateScroll();
  const float text_x = Bounds().left + kContentInset - scroll_offset_;
  const bool has_text = !text_.empty();
  const bool has_preedit = !preedit_.empty();
  // CaretLocalX() includes the preedit width, so the caret sits after the
  // composition; the preedit itself starts at the committed-text caret.
  const float caret_local = CaretLocalX();
  const float caret_x = text_x + caret_local;
  const std::string_view baseline_text =
      has_text ? std::string_view{text_}
               : (has_preedit ? std::string_view{preedit_} : placeholder_);
  const TextMetrics metrics = FontMetrics::Instance().Measure(baseline_text, font_size_);
  const float text_y = Bounds().top + CenteredTextBaseline(metrics, Bounds().Height());

  context.Save();
  context.ClipRect(ContentBounds());

  // Selection highlight behind the text. It is shown whether or not the field
  // is focused so a programmatic SelectAll is visible immediately.
  if (HasSelection()) {
    const float start_x =
        text_x + FontMetrics::Instance()
                     .Measure(std::string_view{text_}.substr(0, SelectionStart()), font_size_)
                     .width;
    const float end_x =
        text_x + FontMetrics::Instance()
                     .Measure(std::string_view{text_}.substr(0, SelectionEnd()), font_size_)
                     .width;
    context.DrawRect(
        {start_x, Bounds().top + kSelectionInset, end_x, Bounds().bottom - kSelectionInset},
        Color::FromRgba8(58, 106, 178, 160));
  }

  if (!has_text && !has_preedit) {
    if (!placeholder_.empty()) {
      context.DrawText(placeholder_, {text_x, text_y}, font_size_, Color::FromRgba8(110, 118, 132));
    }
  } else if (has_text) {
    context.DrawText(text_, {text_x, text_y}, font_size_, Color::FromRgba8(235, 238, 245));
  }

  if (has_preedit) {
    // The composition is drawn at the caret in the accent color with an
    // underline so it is visibly distinct from committed text.
    const float preedit_width = FontMetrics::Instance().Measure(preedit_, font_size_).width;
    const float preedit_x = text_x + caret_local - preedit_width;
    const Color preedit_color = Color::FromRgba8(140, 190, 255);
    context.DrawText(preedit_, {preedit_x, text_y}, font_size_, preedit_color);
    context.DrawRect({preedit_x, text_y + 2.0F, preedit_x + preedit_width, text_y + 3.0F},
                     preedit_color);
  }

  if (focused) {
    context.DrawRect(
        {caret_x, Bounds().top + kCaretInset, caret_x + 1.5F, Bounds().bottom - kCaretInset},
        Color::FromRgba8(88, 166, 255));
  }

  context.Restore();
}

void TextField::CollectSemantics(SemanticsNode& node) const {
  Widget::CollectSemantics(node);
  if (node.label.empty()) {
    node.label = placeholder_;
  }
  if (node.hint.empty()) {
    node.hint = placeholder_;
  }
  node.value = text_;
  node.actions |= SemanticAction::kTap | SemanticAction::kSetText;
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
    // Declarative configuration from Build(): OnUpdate() may refresh it when
    // the field is rebuilt, and a rebuild that omits it clears it.
    widget->on_changed_ = *options.on_changed;
    widget->on_changed_configured_ = true;
  }
  if (options.on_submit.has_value()) {
    widget->on_submit_ = *options.on_submit;
    widget->on_submit_configured_ = true;
  }
  for (const auto& child : options.children) {
    widget->AddChild(child);
  }
  return widget;
}

}  // namespace lume
