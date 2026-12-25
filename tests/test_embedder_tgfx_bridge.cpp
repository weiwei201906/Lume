// The platform and backend axes of the Tgfx bridge are independent.
//
// platform.h exposes only an opaque PlatformNativeSurface and names no Tgfx
// type; src/embedder/tgfx_bridge_* validates the pair against one compatibility
// table and the selected backend translation unit creates the window. These
// tests check that table and the compiled backend identity, then drive
// NativeWindow with a fake platform and a fake backend factory chosen
// independently: either axis can change without touching the other.
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>
#include <vector>

#include "embedder/platform_window_test_seam.h"
#include "embedder/tgfx_bridge.h"
#include "embedder/tgfx_bridge_test_seam.h"
#include "platform.h"

import std;
import lume;

namespace {

using lume::detail::NativeSurfaceKind;
using lume::detail::PlatformNativeSurface;
using lume::detail::TgfxBackend;

constexpr std::array<TgfxBackend, 4> kBackends = {TgfxBackend::OpenGL, TgfxBackend::Vulkan,
                                                  TgfxBackend::D3D12, TgfxBackend::Metal};
constexpr std::array<NativeSurfaceKind, 5> kKinds = {
    NativeSurfaceKind::None,      NativeSurfaceKind::X11Window,       NativeSurfaceKind::Win32Hwnd,
    NativeSurfaceKind::MacOSView, NativeSurfaceKind::MacOSMetalLayer,
};

auto ExpectedSupported(TgfxBackend backend, NativeSurfaceKind kind) -> bool {
  switch (backend) {
    case TgfxBackend::OpenGL:
      return kind == NativeSurfaceKind::X11Window || kind == NativeSurfaceKind::Win32Hwnd ||
             kind == NativeSurfaceKind::MacOSView;
    case TgfxBackend::Vulkan:
    case TgfxBackend::D3D12:
      return kind == NativeSurfaceKind::Win32Hwnd;
    case TgfxBackend::Metal:
      return kind == NativeSurfaceKind::MacOSMetalLayer;
  }
  return false;
}

// The full backend x native-surface matrix, independent of the host build.
auto TestCompatibilityMatrix() -> bool {
  for (const TgfxBackend backend : kBackends) {
    if (std::string_view{lume::detail::BackendName(backend)}.empty()) {
      return false;
    }
    for (const NativeSurfaceKind kind : kKinds) {
      if (lume::detail::IsNativeSurfaceSupported(backend, kind) !=
          ExpectedSupported(backend, kind)) {
        return false;
      }
      if (std::string_view{lume::detail::NativeSurfaceKindName(kind)}.empty()) {
        return false;
      }
    }
  }
  // A table that accepted every pair would pass the loop above; these reject
  // the wrong-platform handles explicitly.
  if (lume::detail::IsNativeSurfaceSupported(TgfxBackend::Metal, NativeSurfaceKind::X11Window)) {
    return false;
  }
  if (lume::detail::IsNativeSurfaceSupported(TgfxBackend::Vulkan, NativeSurfaceKind::MacOSView)) {
    return false;
  }
  if (lume::detail::IsNativeSurfaceSupported(TgfxBackend::D3D12, NativeSurfaceKind::X11Window)) {
    return false;
  }
  if (lume::detail::IsNativeSurfaceSupported(TgfxBackend::OpenGL, NativeSurfaceKind::None)) {
    return false;
  }
  return true;
}

auto TestCompiledBackendMatchesBuild() -> bool {
#if defined(LUME_BACKEND_VULKAN)
  return lume::detail::CompiledTgfxBackend() == TgfxBackend::Vulkan;
#elif defined(LUME_BACKEND_D3D12)
  return lume::detail::CompiledTgfxBackend() == TgfxBackend::D3D12;
#elif defined(LUME_BACKEND_METAL)
  return lume::detail::CompiledTgfxBackend() == TgfxBackend::Metal;
#else
  return lume::detail::CompiledTgfxBackend() == TgfxBackend::OpenGL;
#endif
}

struct BridgeFakeState {
  PlatformNativeSurface surface;
  int create_count = 0;
  int close_count = 0;
  int window_thread_calls = 0;
  int factory_calls = 0;
  PlatformNativeSurface factory_surface;
  bool factory_ran = false;
  bool factory_ran_on_window_thread = false;
};

BridgeFakeState* g_bridge_state = nullptr;

// A platform fake: it reports the native surface of its choosing and never
// creates a Tgfx window. The compiled bridge must decide whether a backend can
// use that surface.
class FakePlatformWindow final : public lume::detail::TestPlatformWindow {
 public:
  auto Create(int width, int height, std::string_view /*title*/) -> bool override {
    if (g_bridge_state == nullptr) {
      return false;
    }
    ++g_bridge_state->create_count;
    width_ = width;
    height_ = height;
    return true;
  }

  void Close() override {
    if (g_bridge_state != nullptr) {
      ++g_bridge_state->close_count;
    }
  }

  [[nodiscard]] auto Width() const -> int override {
    return width_;
  }

  [[nodiscard]] auto Height() const -> int override {
    return height_;
  }

  [[nodiscard]] auto NativeSurface() const -> PlatformNativeSurface override {
    return g_bridge_state == nullptr ? PlatformNativeSurface{} : g_bridge_state->surface;
  }

  void RunOnWindowThread(const std::function<void()>& task) override {
    if (g_bridge_state != nullptr) {
      ++g_bridge_state->window_thread_calls;
    }
    task();
  }

 private:
  int width_ = 0;
  int height_ = 0;
};

auto MakeFakeWindow() -> std::unique_ptr<lume::detail::TestPlatformWindow> {
  return std::make_unique<FakePlatformWindow>();
}

// Installs one fake platform and one fake backend factory for a test, and
// restores both real factories on exit.
class BridgeSeamGuard {
 public:
  BridgeSeamGuard(BridgeFakeState* state, lume::detail::TestTgfxWindowFactory factory)
      : previous_factory_(lume::detail::GetTestTgfxWindowFactory()) {
    g_bridge_state = state;
    lume::detail::SetTestPlatformWindowFactory(&MakeFakeWindow);
    lume::detail::SetTestTgfxWindowFactory(factory);
  }

  ~BridgeSeamGuard() {
    lume::detail::SetTestTgfxWindowFactory(previous_factory_);
    lume::detail::SetTestPlatformWindowFactory(nullptr);
    g_bridge_state = nullptr;
  }

  BridgeSeamGuard(const BridgeSeamGuard&) = delete;
  BridgeSeamGuard& operator=(const BridgeSeamGuard&) = delete;

 private:
  lume::detail::TestTgfxWindowFactory previous_factory_ = nullptr;
};

// Fake backend A: records the platform surface it was handed and refuses to
// create a window, like a backend whose native window creation failed.
auto FakeBackendA(int surface_kind, void* surface_handle) -> std::shared_ptr<tgfx::Window> {
  if (g_bridge_state != nullptr) {
    ++g_bridge_state->factory_calls;
    g_bridge_state->factory_surface = PlatformNativeSurface{
        static_cast<NativeSurfaceKind>(surface_kind), surface_handle};
    g_bridge_state->factory_ran = true;
    g_bridge_state->factory_ran_on_window_thread = g_bridge_state->window_thread_calls != 0;
  }
  return nullptr;
}

// Fake backend B: the same seam with a different backend identity. The
// platform fake is unchanged, so the backend axis varies on its own.
auto FakeBackendB(int surface_kind, void* surface_handle) -> std::shared_ptr<tgfx::Window> {
  if (g_bridge_state != nullptr) {
    ++g_bridge_state->factory_calls;
    g_bridge_state->factory_surface = PlatformNativeSurface{
        static_cast<NativeSurfaceKind>(surface_kind), surface_handle};
    g_bridge_state->factory_ran = true;
    g_bridge_state->factory_ran_on_window_thread = g_bridge_state->window_thread_calls != 0;
  }
  return nullptr;
}

// Same platform fake, two different backend factories: NativeWindow routes the
// Create through the bridge seam and hands the fake backend the platform's
// opaque native surface on the window thread.
auto TestBackendVariesWithPlatformFixed() -> bool {
  BridgeFakeState state;
  state.surface = {NativeSurfaceKind::Win32Hwnd,
                   reinterpret_cast<void*>(static_cast<std::uintptr_t>(0x1234))};
  for (const auto factory : {&FakeBackendA, &FakeBackendB}) {
    state.factory_calls = 0;
    state.factory_ran = false;
    state.factory_ran_on_window_thread = false;
    state.window_thread_calls = 0;
    state.create_count = 0;
    state.close_count = 0;
    const BridgeSeamGuard guard(&state, factory);
    lume::NativeWindow window;
    if (window.Create(320, 200, "Lume", "")) {
      return false;
    }
    if (state.create_count != 1 || state.close_count != 1 || state.factory_calls != 1 ||
        !state.factory_ran || state.factory_surface.kind != state.surface.kind ||
        state.factory_surface.handle != state.surface.handle) {
      return false;
    }
    // The bridge asked the platform to run Tgfx window creation on its window
    // thread, and the fake factory observed that context.
    if (state.window_thread_calls != 1 || !state.factory_ran_on_window_thread) {
      return false;
    }
    window.Close();
    if (state.close_count != 1) {
      return false;
    }
  }
  return true;
}

// Same fake backend factory, two different platform surfaces: the platform
// axis varies on its own and the backend simply receives whatever opaque
// surface the platform reported.
auto TestPlatformVariesWithBackendFixed() -> bool {
  const std::array<PlatformNativeSurface, 2> surfaces = {
      PlatformNativeSurface{NativeSurfaceKind::X11Window,
                            reinterpret_cast<void*>(static_cast<std::uintptr_t>(0x20))},
      PlatformNativeSurface{NativeSurfaceKind::MacOSView,
                            reinterpret_cast<void*>(static_cast<std::uintptr_t>(0x30))},
  };
  for (const PlatformNativeSurface& surface : surfaces) {
    BridgeFakeState state;
    state.surface = surface;
    const BridgeSeamGuard guard(&state, &FakeBackendA);
    lume::NativeWindow window;
    if (window.Create(320, 200, "Lume", "")) {
      return false;
    }
    if (state.factory_calls != 1 || state.factory_surface.kind != surface.kind ||
        state.factory_surface.handle != surface.handle || state.close_count != 1) {
      return false;
    }
  }
  return true;
}

// With no backend seam installed, the real bridge decides: a platform surface
// the compiled backend cannot consume fails closed before any Tgfx call, and a
// missing handle fails closed even for a supported kind.
auto TestRealBridgeRejectsMismatchedSurface() -> bool {
  const TgfxBackend compiled = lume::detail::CompiledTgfxBackend();
  for (const NativeSurfaceKind kind : kKinds) {
    if (lume::detail::IsNativeSurfaceSupported(compiled, kind)) {
      continue;
    }
    for (const bool with_handle : {false, true}) {
      BridgeFakeState state;
      state.surface.kind = kind;
      state.surface.handle =
          with_handle ? reinterpret_cast<void*>(static_cast<std::uintptr_t>(0x1)) : nullptr;
      const BridgeSeamGuard guard(&state, nullptr);
      lume::NativeWindow window;
      if (window.Create(320, 200, "Lume", "")) {
        return false;
      }
      if (state.create_count != 1 || state.close_count != 1 || state.factory_calls != 0) {
        return false;
      }
      if (window.Width() != 0 || window.Height() != 0) {
        return false;
      }
    }
  }
  // A handle kind the compiled backend supports still fails closed when the
  // platform reports no actual handle; the backend factory is never reached.
  for (const NativeSurfaceKind kind : kKinds) {
    if (!lume::detail::IsNativeSurfaceSupported(compiled, kind)) {
      continue;
    }
    BridgeFakeState state;
    state.surface = {kind, nullptr};
    const BridgeSeamGuard guard(&state, nullptr);
    lume::NativeWindow window;
    if (window.Create(320, 200, "Lume", "")) {
      return false;
    }
    if (state.create_count != 1 || state.close_count != 1 || state.factory_calls != 0) {
      return false;
    }
  }
  return true;
}

}  // namespace

auto main() -> int {
  const bool ok = TestCompatibilityMatrix() && TestCompiledBackendMatchesBuild() &&
                  TestBackendVariesWithPlatformFixed() && TestPlatformVariesWithBackendFixed() &&
                  TestRealBridgeRejectsMismatchedSurface();
  if (!ok) {
    return 1;
  }
  std::println("test_embedder_tgfx_bridge: ok");
  return 0;
}
