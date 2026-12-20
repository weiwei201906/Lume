// Raw input events shared by the platform adapters and the embedder's private
// test seam. Kept free of any tgfx declaration so tests can include it without
// pulling in the graphics headers.
#pragma once

#include <string>

namespace lume::detail {

// Bits carried in RawPointerEvent/RawKeyEvent::modifiers. Platform adapters set
// them from their native key state; the embedder maps them to lume::KeyModifiers.
inline constexpr int kModifierShift = 1 << 0;
inline constexpr int kModifierCtrl = 1 << 1;
inline constexpr int kModifierAlt = 1 << 2;

// A pointer event in physical client pixels of the native window. The embedder
// converts it to logical DIPs (physical / PlatformWindow::DpiScale()) before
// dispatching it to widgets.
struct RawPointerEvent {
  int action = 0;
  int button = 0;
  float x = 0.0F;
  float y = 0.0F;
  // Pointer identity. 0 is the mouse/primary pointer; adapters that report
  // multiple simultaneous contacts assign stable ids greater than zero.
  int pointer_id = 0;
};

struct RawKeyEvent {
  int action = 0;
  int code = 0;
  char32_t character = 0;
  // Bit mask of kModifierShift/kModifierCtrl/kModifierAlt held at event time.
  int modifiers = 0;
  // IME payload (UTF-8) for action 3 (preedit update) and 4 (commit). Empty
  // for ordinary key and character events.
  std::string text;
};

}  // namespace lume::detail
