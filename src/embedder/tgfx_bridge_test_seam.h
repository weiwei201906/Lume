// Private test seam for the Tgfx backend bridge.
//
// NativeWindow::Create asks detail::CreateTgfxWindow() for the Tgfx window. A
// test can replace that backend factory independently of the platform fake in
// platform_window_test_seam.h: the factory receives the opaque native surface
// the platform reported and can fail without a GPU. Returning nullptr models a
// backend that cannot create a window; a test
// that only needs Create to succeed uses the render-ready platform fake.
#pragma once

#include <memory>

#include "tgfx/gpu/Window.h"

namespace lume::detail {

// The factory receives the kind and handle of the opaque native surface the
// platform reported, not the platform window itself. Passing the two fields
// keeps this seam free of platform.h / platform_surface.h: a header included in
// the global module fragment must not attach those module-owned types to the
// global module, or their mangled names would stop matching the library.
using TestTgfxWindowFactory = std::shared_ptr<tgfx::Window> (*)(int surface_kind,
                                                                void* surface_handle);

// Process-wide factory slot. Tests set it before creating a NativeWindow and
// reset it with nullptr afterwards. It overrides only the backend bridge; the
// platform adapter (real or fake) is still selected independently.
inline auto& TestTgfxWindowFactorySlot() noexcept {
  static TestTgfxWindowFactory factory = nullptr;
  return factory;
}

inline auto GetTestTgfxWindowFactory() noexcept -> TestTgfxWindowFactory {
  return TestTgfxWindowFactorySlot();
}

inline void SetTestTgfxWindowFactory(TestTgfxWindowFactory factory) noexcept {
  TestTgfxWindowFactorySlot() = factory;
}

}  // namespace lume::detail
