// macOS/Metal bridge: a CAMetalLayer becomes a Tgfx Metal window.
//
// Selected by build.mcpp for platform=macos, backend=metal. This is a
// non-module Objective-C++ translation unit, like platform/macos.mm: Clang
// cannot load a C++ PCM into an Objective-C++ TU, so it includes the bridge
// headers textually. CreateTgfxWindow() runs CreateBackendTgfxWindow() on the
// window thread through PlatformWindow::RunOnWindowThread(), which is the
// AppKit main thread for MacWindow.
#if defined(__APPLE__)

#include <memory>

#include <glog/logging.h>

#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>

#include "tgfx/gpu/metal/MetalWindow.h"

#include "platform.h"
#include "tgfx_bridge.h"
#include "tgfx_bridge_backend.h"

namespace lume::detail {

auto CreateBackendTgfxWindow(const PlatformNativeSurface& surface)
    -> std::shared_ptr<tgfx::Window> {
  if (surface.kind != NativeSurfaceKind::MacOSMetalLayer || surface.handle == nullptr) {
    LOG(ERROR) << "tgfx bridge (macos/metal): expected a CAMetalLayer surface, got '"
               << NativeSurfaceKindName(surface.kind) << "'";
    return nullptr;
  }
  CAMetalLayer* layer = static_cast<CAMetalLayer*>(surface.handle);
  std::shared_ptr<tgfx::Window> window;
  @autoreleasepool {
    window = tgfx::MetalWindow::MakeFrom(layer);
  }
  if (window == nullptr) {
    LOG(ERROR) << "tgfx bridge (macos/metal): Tgfx could not create a Metal window for the layer";
  }
  return window;
}

}  // namespace lume::detail

#else

// Only build.mcpp's macOS selection adds this translation unit.

#endif  // defined(__APPLE__)
