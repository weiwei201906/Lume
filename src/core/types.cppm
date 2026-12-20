// Lume core value types: geometry, color, and small utility vocabulary.
module;

#include <cstdint>
#include <string>

export module lume.core;

export namespace lume {

struct Point {
  float x = 0.0F;
  float y = 0.0F;

  // Written out instead of defaulted: GCC 16.2 can crash while importing a
  // module that exports a defaulted comparison operator and a consumer TU
  // actually uses it. See the note on Color::operator==.
  friend constexpr auto operator==(const Point& left, const Point& right) -> bool {
    return left.x == right.x && left.y == right.y;
  }
};

enum class PointerAction : std::uint8_t {
  kDown,
  kUp,
  kMove,
};

enum class PointerButton : std::uint8_t {
  kNone,
  kLeft,
  kRight,
  kMiddle,
};

struct PointerEvent {
  PointerAction action = PointerAction::kMove;
  PointerButton button = PointerButton::kNone;
  float x = 0.0F;
  float y = 0.0F;
  // Pointer identity. 0 is the mouse (and every single-pointer adapter and
  // legacy caller). Simultaneous contacts carry distinct ids so WidgetTree can
  // keep capture and click targets per pointer; a widget that only understands
  // one pointer can compare this against the id it started tracking.
  std::uint32_t pointer_id = 0;
};

enum class KeyAction : std::uint8_t {
  kDown,
  kUp,
  kChar,
  // IME composition update (event.text is the current preedit, possibly
  // empty) and IME commit (event.text is the final committed text).
  kPreedit,
  kCommit,
};

enum class KeyCode : std::uint8_t {
  kUnknown,
  kBackspace,
  kEnter,
  kEscape,
  kTab,
  kLeft,
  kRight,
  kUp,
  kDown,
  kDelete,
  kA,
};

// Modifier keys held when a key event was produced. Plain value type: tests
// construct it directly and platform adapters fill it from the OS key state.
struct KeyModifiers {
  bool shift = false;
  bool ctrl = false;
  bool alt = false;

  [[nodiscard]] constexpr auto Any() const noexcept -> bool {
    return shift || ctrl || alt;
  }

  // Written out instead of defaulted: GCC 16.2 can crash while importing a
  // module that exports a defaulted comparison operator and a consumer TU
  // actually uses it.
  friend constexpr auto operator==(const KeyModifiers& left, const KeyModifiers& right) -> bool {
    return left.shift == right.shift && left.ctrl == right.ctrl && left.alt == right.alt;
  }
};

struct KeyEvent {
  KeyAction action = KeyAction::kDown;
  KeyCode code = KeyCode::kUnknown;
  char32_t character = 0;
  KeyModifiers modifiers;
  // IME payload for KeyAction::kPreedit and KeyAction::kCommit. Ordinary key
  // and character events leave it empty, so existing event construction and
  // comparison stay source-compatible.
  std::string text;
};

struct Size {
  float width = 0.0F;
  float height = 0.0F;

  // Same GCC 16.2 module-import workaround as Point.
  friend constexpr auto operator==(const Size& left, const Size& right) -> bool {
    return left.width == right.width && left.height == right.height;
  }
};

struct Rect {
  float left = 0.0F;
  float top = 0.0F;
  float right = 0.0F;
  float bottom = 0.0F;

  [[nodiscard]] static constexpr auto FromLtrb(float left, float top, float right,
                                               float bottom) noexcept -> Rect {
    return Rect{left, top, right, bottom};
  }

  [[nodiscard]] static constexpr auto FromOriginSize(Point origin, Size size) noexcept -> Rect {
    return Rect{origin.x, origin.y, origin.x + size.width, origin.y + size.height};
  }

  [[nodiscard]] constexpr auto Width() const noexcept -> float {
    return right - left;
  }

  [[nodiscard]] constexpr auto Height() const noexcept -> float {
    return bottom - top;
  }

  [[nodiscard]] constexpr auto Contains(const Point& point) const noexcept -> bool {
    return point.x >= left && point.x < right && point.y >= top && point.y < bottom;
  }

  // Same GCC 16.2 module-import workaround as Point.
  friend constexpr auto operator==(const Rect& left, const Rect& right) -> bool {
    return left.left == right.left && left.top == right.top && left.right == right.right &&
           left.bottom == right.bottom;
  }
};

struct Color {
  float red = 0.0F;
  float green = 0.0F;
  float blue = 0.0F;
  float alpha = 1.0F;

  [[nodiscard]] static constexpr auto FromRgba8(std::uint8_t red, std::uint8_t green,
                                                std::uint8_t blue,
                                                std::uint8_t alpha = 255) noexcept -> Color {
    constexpr float kScale = 1.0F / 255.0F;
    return Color{
        static_cast<float>(red) * kScale,
        static_cast<float>(green) * kScale,
        static_cast<float>(blue) * kScale,
        static_cast<float>(alpha) * kScale,
    };
  }

  [[nodiscard]] static constexpr auto Transparent() noexcept -> Color {
    return Color{0.0F, 0.0F, 0.0F, 0.0F};
  }

  // Written out instead of defaulted: GCC 16.2 can crash while importing a
  // module that exports a defaulted comparison operator and a consumer TU
  // actually uses it.
  friend constexpr auto operator==(const Color& left, const Color& right) -> bool {
    return left.red == right.red && left.green == right.green && left.blue == right.blue &&
           left.alpha == right.alpha;
  }
};

// An 8-bit-per-channel sRGB color packed into four bytes. Render commands store
// this form instead of Color: the command stream stays small and the embedder
// can build a backend color from the bytes directly, without clamping or
// rounding the floats a second time. Widgets keep using Color; conversion
// happens once when a command is recorded.
struct Rgba8 {
  std::uint8_t red = 0;
  std::uint8_t green = 0;
  std::uint8_t blue = 0;
  std::uint8_t alpha = 255;

  [[nodiscard]] static constexpr auto FromColor(const Color& color) noexcept -> Rgba8 {
    return Rgba8{ToByte(color.red), ToByte(color.green), ToByte(color.blue), ToByte(color.alpha)};
  }

  [[nodiscard]] constexpr auto ToColor() const noexcept -> Color {
    constexpr float kScale = 1.0F / 255.0F;
    return Color{
        static_cast<float>(red) * kScale,
        static_cast<float>(green) * kScale,
        static_cast<float>(blue) * kScale,
        static_cast<float>(alpha) * kScale,
    };
  }

  friend constexpr auto operator==(const Rgba8& left, const Rgba8& right) -> bool {
    return left.red == right.red && left.green == right.green && left.blue == right.blue &&
           left.alpha == right.alpha;
  }

 private:
  // Rounds to the nearest 8-bit value; real-valued colors may exceed [0, 1]
  // (tgfx allows HDR values), so clamp before quantizing.
  [[nodiscard]] static constexpr auto ToByte(float value) noexcept -> std::uint8_t {
    const float clamped = value < 0.0F ? 0.0F : (value > 1.0F ? 1.0F : value);
    return static_cast<std::uint8_t>((clamped * 255.0F) + 0.5F);
  }
};

}  // namespace lume
