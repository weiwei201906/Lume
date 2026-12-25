// Opaque native surface contract shared by platform adapters and the Tgfx
// bridge. Kept free of every Tgfx declaration and of PlatformWindow so the
// platform test seam can include it without pulling in the platform interface.
#pragma once

#include <cstdint>

namespace lume::detail {

// The kind of native surface an adapter reports. The bridge checks the kind
// against the backend it was compiled for; a mismatch fails closed in the
// bridge instead of being cast to the wrong handle type.
enum class NativeSurfaceKind : std::uint8_t {
  kNone = 0,
  X11Window,        // Linux: X11 Window (XID) stored as uintptr_t in `handle`
  Win32Hwnd,        // Windows: HWND
  MacOSView,        // macOS CGL: NSView*
  MacOSMetalLayer,  // macOS Metal: CAMetalLayer*
};

// An opaque handle to the OS surface a platform window exposes to a graphics
// backend. It is deliberately not a Tgfx type and owns nothing: the platform
// window keeps the native handle alive until the bridge's Tgfx window has been
// released.
struct PlatformNativeSurface {
  NativeSurfaceKind kind = NativeSurfaceKind::kNone;
  void* handle = nullptr;

  [[nodiscard]] auto IsValid() const noexcept -> bool {
    return kind != NativeSurfaceKind::kNone && handle != nullptr;
  }
};

}  // namespace lume::detail
