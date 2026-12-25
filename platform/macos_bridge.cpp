// C++ module bridge for the Objective-C++ macOS adapter.
//
// Clang cannot load a pure-C++ PCM into an Objective-C++ translation unit, so
// platform/macos.mm is a non-module TU that owns Cocoa and exports one opaque
// factory. This small module TU defines the PlatformWindow factory that
// lume.embedder imports.
module;

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

module lume.embedder;

#include "platform.h"

// The factory symbol is a C ABI name shared with platform/macos.mm, so the
// Google-style function naming policy does not apply to it.
// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" auto lume_create_macos_window() -> void*;

namespace lume::detail {

auto CreatePlatformWindow() -> std::unique_ptr<PlatformWindow> {
  return std::unique_ptr<PlatformWindow>(static_cast<PlatformWindow*>(lume_create_macos_window()));
}

}  // namespace lume::detail
