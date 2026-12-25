// Private interface between the Lume embedder and the Tgfx backend bridge.
//
// Platform adapters expose an opaque PlatformNativeSurface (platform.h) and
// never name a Tgfx type. This header and the bridge translation units under
// src/embedder/tgfx_bridge_* are the only bridge between the two axes:
//
//   - `CompiledTgfxBackend()` is the backend build.mcpp selected with
//     LUME_BACKEND_*.
//   - `IsNativeSurfaceSupported()` is the complete platform/backend
//     compatibility table. An unsupported pair fails closed in the bridge
//     instead of being cast to the wrong native handle type.
//   - `CreateTgfxWindow()` is the only entry point the embedder calls.
//
// This header includes the Tgfx Window declaration explicitly, so including it
// needs no include order with other Tgfx headers. Bridge translation units
// include tgfx/gpu/Window.h in their global module fragment before this header.
#pragma once

#include <cstdint>
#include <memory>

#include "platform.h"
#include "tgfx/gpu/Window.h"

namespace lume::detail {

// The graphics backend selected at build time.
enum class TgfxBackend : std::uint8_t { OpenGL, Vulkan, D3D12, Metal };

// The backend this translation unit was compiled for. build.mcpp defines
// exactly one LUME_BACKEND_* macro; an unset macro means OpenGL, matching the
// absent/empty marker default.
[[nodiscard]] constexpr auto CompiledTgfxBackend() -> TgfxBackend {
#if defined(LUME_BACKEND_VULKAN)
  return TgfxBackend::Vulkan;
#elif defined(LUME_BACKEND_D3D12)
  return TgfxBackend::D3D12;
#elif defined(LUME_BACKEND_METAL)
  return TgfxBackend::Metal;
#else
  return TgfxBackend::OpenGL;
#endif
}

[[nodiscard]] constexpr auto BackendName(TgfxBackend backend) -> const char* {
  switch (backend) {
    case TgfxBackend::OpenGL:
      return "opengl";
    case TgfxBackend::Vulkan:
      return "vulkan";
    case TgfxBackend::D3D12:
      return "d3d12";
    case TgfxBackend::Metal:
      return "metal";
  }
  return "unknown";
}

[[nodiscard]] constexpr auto NativeSurfaceKindName(NativeSurfaceKind kind) -> const char* {
  switch (kind) {
    case NativeSurfaceKind::kNone:
      return "none";
    case NativeSurfaceKind::X11Window:
      return "x11-window";
    case NativeSurfaceKind::Win32Hwnd:
      return "win32-hwnd";
    case NativeSurfaceKind::MacOSView:
      return "macos-view";
    case NativeSurfaceKind::MacOSMetalLayer:
      return "macos-metal-layer";
  }
  return "unknown";
}

// True only for the platform/backend pairs a bridge exists for. The whole
// dispatch table is stated here so a new backend or platform cannot silently
// accept another platform's handle.
[[nodiscard]] constexpr auto IsNativeSurfaceSupported(TgfxBackend backend, NativeSurfaceKind kind)
    -> bool {
  switch (backend) {
    case TgfxBackend::OpenGL:
      return kind == NativeSurfaceKind::X11Window || kind == NativeSurfaceKind::Win32Hwnd ||
             kind == NativeSurfaceKind::MacOSView;
    case TgfxBackend::Vulkan:
      return kind == NativeSurfaceKind::Win32Hwnd;
    case TgfxBackend::D3D12:
      return kind == NativeSurfaceKind::Win32Hwnd;
    case TgfxBackend::Metal:
      return kind == NativeSurfaceKind::MacOSMetalLayer;
  }
  return false;
}

// Creates the backend window for `platform`'s native surface on the platform's
// window thread. Returns nullptr when the compiled backend cannot use that
// surface kind, when the platform has no valid surface, or when Tgfx cannot
// create the window. Tests can replace the backend factory through
// tgfx_bridge_test_seam.h.
auto CreateTgfxWindow(PlatformWindow& platform) -> std::shared_ptr<tgfx::Window>;

}  // namespace lume::detail
