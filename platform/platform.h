// Private interface between the native window adapters and the Lume embedder.
//
// This header is platform-only: it names no Tgfx type and includes no Tgfx
// header, so an adapter can be compiled without seeing the graphics backend.
// An adapter creates the OS window and reports an opaque PlatformNativeSurface;
// the backend bridge under src/embedder/tgfx_bridge* is the only code that
// turns that handle into a Tgfx window. The two axes therefore vary
// independently: a platform adapter never branches on LUME_BACKEND_*, and a
// bridge never knows how the native handle was created.
#pragma once

#include <functional>
#include <memory>
#include <string_view>
#include <vector>

#include "platform_events.h"
#include "platform_surface.h"

namespace lume::detail {

class PlatformWindow {
 public:
  PlatformWindow() = default;
  virtual ~PlatformWindow() = default;

  PlatformWindow(const PlatformWindow&) = delete;
  PlatformWindow& operator=(const PlatformWindow&) = delete;

  // Creates the native window with a client area of `width` x `height` logical
  // DIPs (96 DPI units). An adapter that applies OS DPI scaling sizes the
  // physical window from DpiScale(); an adapter that does not treats the values
  // as physical pixels. Width()/Height() report the resulting physical size.
  virtual auto Create(int width, int height, std::string_view title) -> bool = 0;
  virtual auto PollEvents(std::vector<RawPointerEvent>& events, std::vector<RawKeyEvent>& keys)
      -> bool = 0;
  virtual void Close() = 0;
  // The native surface a backend bridge can turn into a Tgfx window. Creating
  // that window is the bridge's job (src/embedder/tgfx_bridge.h), not the
  // adapter's.
  [[nodiscard]] virtual auto NativeSurface() const -> PlatformNativeSurface = 0;
  // Physical client area in device pixels: the size of the render target and
  // the coordinate space of RawPointerEvent.
  [[nodiscard]] virtual auto Width() const -> int = 0;
  [[nodiscard]] virtual auto Height() const -> int = 0;

  // Physical device pixels per logical DIP (96 DPI units): 1.0 at 100%, 1.5 at
  // 150%, 2.0 at 200%. The default 1.0 keeps adapters without DPI scaling in
  // physical-pixel space. A single-window adapter may update the value at
  // runtime (on Windows, when WM_DPICHANGED arrives); callers read it through
  // NativeWindow, which performs all logical/physical conversions.
  [[nodiscard]] virtual auto DpiScale() const -> float = 0;

  // Runs a task on the thread that owns the native window, which is the only
  // thread allowed to create the platform's render target (on macOS, AppKit and
  // CGL require the main thread). The embedder uses this for surface creation;
  // adapters whose window thread is the caller's run the task directly. The
  // call is synchronous and the task must have completed before this returns;
  // the caller keeps the platform window alive for its duration.
  virtual void RunOnWindowThread(const std::function<void()>& task) = 0;
};

auto CreatePlatformWindow() -> std::unique_ptr<PlatformWindow>;

// Pumps the native main-thread event queue. Only macOS currently needs this;
// other adapters implement it as a no-op so the UI loop can call it
// unconditionally. C linkage keeps the symbol shared between the module TUs
// that call it and the non-module Objective-C++ macOS adapter that defines it.
// C ABI name shared with platform/macos.mm, so Google naming does not apply.
// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" void lume_pump_platform_main_thread();

}  // namespace lume::detail
