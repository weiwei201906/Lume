// Lume core value types: geometry, color, and small utility vocabulary.
module;

#include <cstdint>

export module lume.core;

export namespace lume {

struct Point {
  float x = 0.0F;
  float y = 0.0F;

  friend constexpr auto operator==(const Point&, const Point&) -> bool = default;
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
};

enum class KeyAction : std::uint8_t {
  kDown,
  kUp,
  kChar,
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
};

struct KeyEvent {
  KeyAction action = KeyAction::kDown;
  KeyCode code = KeyCode::kUnknown;
  char32_t character = 0;
};

struct Size {
  float width = 0.0F;
  float height = 0.0F;

  friend constexpr auto operator==(const Size&, const Size&) -> bool = default;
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

  friend constexpr auto operator==(const Rect&, const Rect&) -> bool = default;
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

  friend constexpr auto operator==(const Color&, const Color&) -> bool = default;
};

}  // namespace lume
