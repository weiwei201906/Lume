// C++ module bridge for the Objective-C++ macOS adapter.
//
// Clang cannot load a pure-C++ PCM into an Objective-C++ translation unit, so
// platform/macos.mm is a non-module TU that owns Cocoa and exports one opaque
// factory. This small module TU defines the PlatformWindow factory that
// lume.embedder imports.
module;

#include <memory>

#include "tgfx/gpu/Window.h"

module lume.embedder;

#include "platform.h"

extern "C" auto lume_create_macos_window() -> void*;

namespace lume::detail {

auto CreatePlatformWindow() -> std::unique_ptr<PlatformWindow> {
  return std::unique_ptr<PlatformWindow>(static_cast<PlatformWindow*>(lume_create_macos_window()));
}

}  // namespace lume::detail
