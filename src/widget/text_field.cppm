// Single-line text field with keyboard editing, selection, IME preedit, and
// horizontal scrolling.
export module lume.widget.text_field;

import std;
import lume.core;
import lume.render;
import lume.widget;

export namespace lume {

// Selection range in UTF-8 byte offsets. Always ordered (start <= end) and
// aligned to code point boundaries; offsets are half-open: [start, end).
struct TextSelection {
  std::size_t start = 0;
  std::size_t end = 0;

  [[nodiscard]] constexpr auto IsCollapsed() const noexcept -> bool {
    return start == end;
  }

  [[nodiscard]] constexpr auto Length() const noexcept -> std::size_t {
    return end - start;
  }
};

class TextField : public Widget {
 public:
  explicit TextField(std::string placeholder = "", float font_size = 16.0F);
  auto SetText(std::string text) -> TextField&;
  auto SetPlaceholder(std::string placeholder) -> TextField&;
  // The field is painted at a fixed layout height; a font size change
  // invalidates paint and the cached caret width only.
  auto SetFontSize(float font_size) -> TextField&;
  auto SetOnChanged(std::function<void(std::string_view)> callback) -> TextField&;
  auto SetOnSubmit(std::function<void(std::string_view)> callback) -> TextField&;

  // Selection. Offsets are UTF-8 byte offsets; setters clamp to the text and
  // snap down to code point boundaries. Keyboard: Shift+Left/Right moves the
  // caret while extending from an anchor, Ctrl+A selects everything, and
  // Backspace/Delete remove a non-collapsed selection. A mouse press places the
  // caret at the nearest boundary and starts an anchor; dragging selects from
  // it using the tree's pointer capture. Selection changes invalidate paint
  // only.
  [[nodiscard]] auto GetSelection() const noexcept -> TextSelection;
  auto SelectAll() -> TextField&;
  // Collapses the selection at the caret (its focus end) without changing text.
  auto ClearSelection() -> TextField&;
  auto SetSelection(std::size_t start, std::size_t end) -> TextField&;

  [[nodiscard]] auto Cursor() const noexcept -> std::size_t {
    return cursor_;
  }

  [[nodiscard]] auto SelectionAnchor() const noexcept -> std::size_t {
    return selection_anchor_;
  }

  // IME composition. SetPreedit replaces the in-progress string shown at the
  // caret; CommitPreedit inserts it at the caret (replacing a selection) and
  // clears it; ClearPreedit cancels it without changing the text. Preedit is
  // painted inline in the accent color with an underline and the caret is drawn
  // after it, so horizontal scrolling keeps the whole composition visible.
  // KeyEvent::kPreedit / KeyEvent::kCommit drive the same state from the
  // platform IME.
  auto SetPreedit(std::string text) -> TextField&;
  auto CommitPreedit() -> TextField&;
  auto ClearPreedit() -> TextField&;

  [[nodiscard]] auto Preedit() const noexcept -> const std::string& {
    return preedit_;
  }

  // Horizontal scrolling. Text, selection highlight, preedit, and caret are
  // clipped to ContentBounds() (the field's inner text area) and shifted left
  // by ScrollOffset() so the caret stays visible. The offset is re-clamped
  // after text, caret, preedit, font, or bounds changes.
  [[nodiscard]] auto ContentBounds() const noexcept -> Rect;
  [[nodiscard]] auto ScrollOffset() const -> float;
  // Absolute x of the caret (after any preedit) in widget coordinates.
  [[nodiscard]] auto CaretX() const -> float;
  // UTF-8 byte offset of the caret boundary nearest to a widget-space x.
  [[nodiscard]] auto CursorAtX(float x) const -> std::size_t;

  auto OnPointerEvent(const PointerEvent& event) -> bool override;
  void OnPointerCancel() override;
  // Ignores cancels for pointers this field is not tracking.
  void OnPointerCancel(const PointerEvent& event) override;
  auto OnKeyEvent(const KeyEvent& event) -> bool override;

  // RTTI-free reconciliation identity for TextField; see Widget::TypeId().
  [[nodiscard]] auto TypeId() const noexcept -> const void* override;

  [[nodiscard]] static auto Build(Widget::Options options = {}) -> std::shared_ptr<TextField>;

  [[nodiscard]] auto Text() const noexcept -> const std::string& {
    return text_;
  }

 protected:
  // Copies placeholder, font size, and base configuration onto a retained
  // field. Callbacks are not copied here (see OnUpdate()); text and cursor are
  // treated as retained state and are only replaced when the rebuilt
  // configuration asks for a different initial text (see configured_text_).
  void UpdateFrom(const Widget& next) override;
  // Adopts declaratively configured on_changed/on_submit callbacks from a
  // rebuilt shell (TextField::Build options) and leaves callbacks installed
  // directly on the retained field untouched; see Widget::OnUpdate().
  void OnUpdate(const Widget& next) override;
  void Paint(PaintContext& context) const override;
  void CollectSemantics(SemanticsNode& node) const override;

 private:
  void InsertCharacter(char32_t character);
  void NotifyChanged();
  [[nodiscard]] auto HasSelection() const noexcept -> bool;
  [[nodiscard]] auto SelectionStart() const noexcept -> std::size_t;
  [[nodiscard]] auto SelectionEnd() const noexcept -> std::size_t;
  void MoveCaret(std::size_t target, bool extend_selection);
  // Width from the text origin to the caret, including any preedit that is
  // drawn before it.
  [[nodiscard]] auto CaretLocalX() const -> float;
  // Width of the committed text plus any preedit.
  [[nodiscard]] auto ContentWidth() const -> float;
  // Clamps and shifts scroll_offset_ so the caret stays inside ContentBounds().
  void UpdateScroll() const;

  std::string text_;
  std::string placeholder_;
  std::string preedit_;
  // Text requested by the constructor/Build options that created this field, as
  // opposed to imperative SetText calls or user typing. Reconciliation compares
  // this against the rebuilt widget's value: equal means "keep the field's
  // current text and cursor", different means "apply the new configured text".
  std::string configured_text_;
  float font_size_;
  std::size_t cursor_ = 0;
  // Selection anchor (the fixed end). cursor_ is the moving/focus end; a
  // selection exists when the two differ. A collapsed selection has
  // selection_anchor_ == cursor_.
  std::size_t selection_anchor_ = 0;
  mutable std::size_t cached_cursor_ = std::numeric_limits<std::size_t>::max();
  mutable float cached_caret_width_ = 0.0F;
  mutable float scroll_offset_ = 0.0F;
  bool dragging_ = false;
  std::uint32_t drag_pointer_id_ = 0;
  std::function<void(std::string_view)> on_changed_;
  std::function<void(std::string_view)> on_submit_;
  // True when the callback came from Widget::Options (TextField::Build) and is
  // therefore declarative configuration that OnUpdate() may refresh. The
  // SetOnChanged/SetOnSubmit setters clear the flag: those callbacks belong to
  // this instance and are never replaced from a rebuilt shell.
  bool on_changed_configured_ = false;
  bool on_submit_configured_ = false;
};

}  // namespace lume
