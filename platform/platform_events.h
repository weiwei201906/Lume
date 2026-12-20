// Raw input events shared by the platform adapters and the embedder's private
// test seam. Kept free of any tgfx declaration so tests can include it without
// pulling in the graphics headers.
#pragma once

namespace lume::detail {

// A pointer event in physical client pixels of the native window. The embedder
// converts it to logical DIPs (physical / PlatformWindow::DpiScale()) before
// dispatching it to widgets.
struct RawPointerEvent {
  int action = 0;
  int button = 0;
  float x = 0.0F;
  float y = 0.0F;
};

struct RawKeyEvent {
  int action = 0;
  int code = 0;
  char32_t character = 0;
};

}  // namespace lume::detail
