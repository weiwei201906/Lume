// macOS/CGL bridge: an NSView becomes a Tgfx CGL window.
//
// Selected by build.mcpp for platform=macos, backend=opengl. This is a
// non-module Objective-C++ translation unit, like platform/macos.mm: Clang
// cannot load a C++ PCM into an Objective-C++ TU, so it includes the bridge
// headers textually. CreateTgfxWindow() runs this bridge on the window thread
// through PlatformWindow::RunOnWindowThread(), which is the AppKit main thread
// for MacWindow. The module-side wrapper in tgfx_bridge.cpp owns the returned
// shared_ptr allocation.
#if defined(__APPLE__)

#include <memory>
#include <utility>

#include <glog/logging.h>

#import <Cocoa/Cocoa.h>

#include "tgfx/gpu/opengl/cgl/CGLWindow.h"

#include "platform.h"
#include "tgfx_bridge.h"
#include "tgfx_bridge_backend.h"

namespace lume::detail {

// C ABI name shared with tgfx_bridge.cpp; Google function naming does not apply.
// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" auto lume_create_macos_tgfx_window(const void* opaque_surface) -> void* {
  const auto* surface = static_cast<const PlatformNativeSurface*>(opaque_surface);
  if (surface->kind != NativeSurfaceKind::MacOSView || surface->handle == nullptr) {
    LOG(ERROR) << "tgfx bridge (macos/opengl): expected an NSView surface, got '"
               << NativeSurfaceKindName(surface->kind) << "'";
    return nullptr;
  }
  NSView* view = static_cast<NSView*>(surface->handle);
  std::shared_ptr<tgfx::Window> window;
  @autoreleasepool {
    window = tgfx::CGLWindow::MakeFrom(view);
  }
  if (window == nullptr) {
    LOG(ERROR) << "tgfx bridge (macos/opengl): Tgfx could not create a CGL window for the view";
  }
  return new std::shared_ptr<tgfx::Window>(std::move(window));
}

}  // namespace lume::detail

#else

// Only build.mcpp's macOS selection adds this translation unit.

#endif  // defined(__APPLE__)
