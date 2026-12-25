// Internal contract between the common Tgfx bridge entry point and the one
// backend translation unit build.mcpp selected for this platform/backend pair.
#pragma once

#include <memory>

#include "platform.h"
#include "tgfx/gpu/Window.h"

namespace lume::detail {

// Turns the platform's native surface into the compiled backend's Tgfx window.
// Exactly one tgfx_bridge_<platform>_<backend> translation unit provides this
// definition. It validates that `surface` is the handle kind its backend
// consumes and returns nullptr for anything else.
auto CreateBackendTgfxWindow(const PlatformNativeSurface& surface) -> std::shared_ptr<tgfx::Window>;

}  // namespace lume::detail
