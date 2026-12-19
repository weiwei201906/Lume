module;

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <glog/logging.h>

#include "tgfx/core/Canvas.h"  // NOLINT(misc-header-include-cycle): Tgfx header cycle
#include "tgfx/core/Color.h"
#include "tgfx/core/Font.h"
#include "tgfx/core/Paint.h"
#include "tgfx/core/RRect.h"
#include "tgfx/core/Rect.h"
#include "tgfx/core/Surface.h"
#include "tgfx/core/TextBlob.h"
#include "tgfx/core/Typeface.h"
#include "tgfx/gpu/Context.h"
#include "tgfx/gpu/Window.h"

#include "native_window_teardown.h"
#include "platform_window_test_seam.h"
#include "text/font_size.h"
#include "text_blob_cache.h"
#include "typeface_cache.h"

module lume.embedder;

import lume.config;
import lume.core;

#include "platform.h"

namespace lume {
namespace {

auto ToByte(float value) -> std::uint8_t {
  const float clamped = std::clamp(value, 0.0F, 1.0F);
  return static_cast<std::uint8_t>(std::lround((clamped * 255.0F)));
}

auto ToTgfxColor(const Color& color) -> tgfx::Color {
  return tgfx::Color::FromRGBA(ToByte(color.red), ToByte(color.green), ToByte(color.blue),
                               ToByte(color.alpha));
}

// Packed command colors are already 8-bit, so the backend color is built
// straight from the bytes with no clamp and no rounding pass.
auto ToTgfxColor(Rgba8 color) -> tgfx::Color {
  return tgfx::Color::FromRGBA(color.red, color.green, color.blue, color.alpha);
}

auto ToTgfxRect(const Rect& rect) -> tgfx::Rect {
  return tgfx::Rect::MakeXYWH(rect.left, rect.top, rect.Width(), rect.Height());
}

// Adapts the test seam to the private platform interface. A regular fake never
// gets a Tgfx window, so tests exercise Create failure and Close cleanup; a
// render-ready fake lets Create succeed so BeginFrame can reach the
// window-thread surface hook, and the fake window reports itself alive until
// Close so a RenderThread loop can run frames through it.
class TestPlatformWindowAdapter final : public detail::PlatformWindow {
 public:
  explicit TestPlatformWindowAdapter(std::unique_ptr<detail::TestPlatformWindow> window)
      : window_(std::move(window)) {}

  auto Create(int width, int height, std::string_view title) -> bool override {
    return window_ != nullptr && window_->Create(width, height, title);
  }

  auto PollEvents(std::vector<detail::RawPointerEvent>& /*events*/,
                  std::vector<detail::RawKeyEvent>& /*keys*/) -> bool override {
    // The fake has no native message loop. It stays alive until Close() so a
    // render-ready fake can drive a real RenderThread for pacing/timeout tests.
    return window_ != nullptr;
  }

  void Close() override {
    if (window_ != nullptr) {
      window_->Close();
    }
  }

  auto CreateTgfxWindow() -> std::shared_ptr<tgfx::Window> override {
    return nullptr;
  }

  void RunOnWindowThread(const std::function<void()>& task) override {
    if (window_ != nullptr) {
      window_->RunOnWindowThread(task);
    } else {
      task();
    }
  }

  [[nodiscard]] auto Width() const -> int override {
    return window_ == nullptr ? 0 : window_->Width();
  }

  [[nodiscard]] auto Height() const -> int override {
    return window_ == nullptr ? 0 : window_->Height();
  }

 private:
  std::unique_ptr<detail::TestPlatformWindow> window_;
};

}  // namespace

struct NativeWindow::Impl {
  std::unique_ptr<detail::PlatformWindow> platform;
  std::shared_ptr<tgfx::Window> tgfx_window;
  std::shared_ptr<tgfx::Device> device;
  tgfx::Context* context = nullptr;
  // True only while this window holds the device's context lock. A failed
  // lockContext() leaves the device unlocked, so Close must not unlock it.
  bool context_locked = false;
  std::shared_ptr<tgfx::Surface> surface;
  tgfx::Canvas* canvas = nullptr;
  // Resolves the default and per-Text typefaces. The loader runs only on a
  // cache miss; failed paths are negative-cached so an invalid font is not
  // reopened on every text command.
  TypefaceCache<tgfx::Typeface> typefaces{
      [](const std::string& path) { return tgfx::Typeface::MakeFromPath(path); }};
  // Input buffers are reused across polls so a frame with no events does not
  // allocate. text_scratch backs the std::string that Tgfx text shaping needs
  // on a cache miss; shaped runs are reused through text_blobs on every hit.
  std::vector<detail::RawPointerEvent> raw_pointer_events;
  std::vector<detail::RawKeyEvent> raw_key_events;
  std::string text_scratch;
  TextBlobCache<tgfx::TextBlob> text_blobs;
  tgfx::Paint paint;
  int surface_width = 0;
  int surface_height = 0;

  // Release steps used by detail::CloseNativeWindowInOrder. Each step is
  // idempotent so Close() can run on a failed or already closed window.
  void ClearCanvas() {
    canvas = nullptr;
  }

  void ReleaseSurface() {
    surface.reset();
    surface_width = 0;
    surface_height = 0;
  }

  void ClearTextBlobs() {
    text_blobs.Clear();
    text_scratch.clear();
  }

  void ReleaseTypefaces() {
    typefaces.Clear();
  }

  void ReleaseContext() {
    context = nullptr;
    if (device != nullptr && context_locked) {
      device->unlock();
    }
    context_locked = false;
  }

  void ReleaseDevice() {
    device.reset();
  }

  void ReleaseTgfxWindow() {
    tgfx_window.reset();
  }

  // Closes the platform window only after every Tgfx object that references
  // its native handle has been released.
  void CloseResources() {
    struct PlatformCloser {
      Impl* self = nullptr;

      void ClosePlatform() {
        if (self->platform != nullptr) {
          self->platform->Close();
          self->platform.reset();
        }
      }
    };

    PlatformCloser closer{this};
    detail::CloseNativeWindowInOrder(*this, closer);
  }
};

NativeWindow::NativeWindow() : impl_(std::make_unique<Impl>()) {}

NativeWindow::~NativeWindow() {
  Close();
}

auto NativeWindow::Create(int width, int height, std::string_view title, std::string_view font_path)
    -> bool {
  // A second Create replaces the previous window. Release its Tgfx resources
  // before touching the platform.
  Close();

  const auto test_factory = detail::GetTestPlatformWindowFactory();
  bool test_render_ready = false;
  if (test_factory != nullptr) {
    auto test_window = test_factory();
    test_render_ready = test_window != nullptr && test_window->IsRenderReady();
    impl_->platform = std::make_unique<TestPlatformWindowAdapter>(std::move(test_window));
  } else {
    impl_->platform = detail::CreatePlatformWindow();
  }
  if (impl_->platform == nullptr || !impl_->platform->Create(width, height, title)) {
    LOG(ERROR) << "platform window creation failed";
    Close();
    return false;
  }

  if (test_render_ready) {
    // Headless test seam: the fake stands in for the Tgfx window, device, and
    // locked context so BeginFrame can reach the RunOnWindowThread
    // surface-creation hook without a GPU. tgfx::Surface::MakeFrom(nullptr,
    // nullptr) is a safe no-op, so a frame still cannot be rendered.
    impl_->raw_pointer_events.reserve(32);
    impl_->raw_key_events.reserve(16);
    (void)impl_->typefaces.SetDefault(font_path, kDefaultFontCandidates);
    return true;
  }

  impl_->tgfx_window = impl_->platform->CreateTgfxWindow();
  if (impl_->tgfx_window == nullptr) {
    LOG(ERROR) << "tgfx could not create a window for the native handle";
    Close();
    return false;
  }
  impl_->device = impl_->tgfx_window->getDevice();
  if (impl_->device == nullptr) {
    LOG(ERROR) << "tgfx window returned no device";
    Close();
    return false;
  }
  impl_->context = impl_->device->lockContext();
  if (impl_->context == nullptr) {
    LOG(ERROR) << "tgfx device could not lock a rendering context";
    Close();
    return false;
  }
  impl_->context_locked = true;
  impl_->raw_pointer_events.reserve(32);
  impl_->raw_key_events.reserve(16);
  // A missing default face is not fatal: a valid per-Text path can still draw,
  // and DrawTextRun resolves the typeface on demand.
  (void)impl_->typefaces.SetDefault(font_path, kDefaultFontCandidates);
  return true;
}

auto NativeWindow::PollEvents(std::vector<PointerEvent>& events, std::vector<KeyEvent>& keys)
    -> bool {
  if (impl_ == nullptr || impl_->platform == nullptr) {
    return false;
  }
  impl_->raw_pointer_events.clear();
  impl_->raw_key_events.clear();
  const bool alive = impl_->platform->PollEvents(impl_->raw_pointer_events, impl_->raw_key_events);
  events.clear();
  keys.clear();
  for (const detail::RawPointerEvent& raw : impl_->raw_pointer_events) {
    PointerEvent event;
    event.action = static_cast<PointerAction>(raw.action);
    event.button = static_cast<PointerButton>(raw.button);
    event.x = raw.x;
    event.y = raw.y;
    events.push_back(event);
  }
  for (const detail::RawKeyEvent& raw : impl_->raw_key_events) {
    KeyEvent event;
    event.action = static_cast<KeyAction>(raw.action);
    event.code = static_cast<KeyCode>(raw.code);
    event.character = raw.character;
    keys.push_back(event);
  }
  return alive;
}

void NativeWindow::PumpMainThread() {
  detail::PumpPlatformMainThread();
}

void NativeWindow::Close() {
  if (impl_ == nullptr) {
    return;
  }
  // Tgfx first, platform last. See native_window_teardown.h for the ordering
  // contract; Close is idempotent and safe before Create or after a failure.
  impl_->CloseResources();
}

auto NativeWindow::BeginFrame(const Color& clear_color) -> bool {
  // A null platform means the window was never created or has been closed. A
  // null context or Tgfx window cannot produce a surface either, but
  // tgfx::Surface::MakeFrom() handles both by returning null, so the request
  // still goes through the platform's window-thread hook.
  if (impl_ == nullptr || impl_->platform == nullptr) {
    return false;
  }
  const int width = Width();
  const int height = Height();
  if (impl_->surface == nullptr || width != impl_->surface_width ||
      height != impl_->surface_height) {
    // On macOS the CGL/Metal render target is created inside Surface::MakeFrom
    // and AppKit requires that to happen on the main thread. Ask the platform
    // to run the creation on its window thread; every other adapter runs the
    // task directly on the render thread.
    impl_->platform->RunOnWindowThread(
        [&] { impl_->surface = tgfx::Surface::MakeFrom(impl_->context, impl_->tgfx_window); });
    impl_->surface_width = width;
    impl_->surface_height = height;
  }
  if (impl_->surface == nullptr) {
    return false;
  }
  impl_->canvas = impl_->surface->getCanvas();
  if (impl_->canvas == nullptr) {
    return false;
  }
  impl_->canvas->clear(ToTgfxColor(clear_color));
  return true;
}

void NativeWindow::DrawRect(const Rect& rect, Rgba8 color) {
  if (impl_ != nullptr && impl_->canvas != nullptr) {
    impl_->paint.setColor(ToTgfxColor(color));
    impl_->canvas->drawRect(ToTgfxRect(rect), impl_->paint);
  }
}

void NativeWindow::DrawRRect(const Rect& rect, Rgba8 color, float radius) {
  if (impl_ != nullptr && impl_->canvas != nullptr) {
    impl_->paint.setColor(ToTgfxColor(color));
    impl_->canvas->drawRRect(tgfx::RRect::MakeRectXY(ToTgfxRect(rect), radius, radius),
                             impl_->paint);
  }
}

void NativeWindow::DrawTextRun(std::string_view text, const Point& origin, float font_size,
                               Rgba8 color, std::string_view font_path) {
  if (impl_ == nullptr || impl_->canvas == nullptr) {
    return;
  }
  // Reject sizes that cannot be shaped before they reach Tgfx or the cache. The
  // CPU metrics path applies the same bounds and falls back deterministically.
  if (!IsValidFontSize(font_size)) {
    return;
  }
  // Resolve the typeface before checking the default: a valid per-Text path must
  // draw even when the window has no default face. The resolved key, not the
  // requested path, keys the blob cache so a fallback shares the default blobs.
  const auto resolved = impl_->typefaces.Resolve(font_path);
  if (resolved.typeface == nullptr) {
    return;
  }
  impl_->paint.setColor(ToTgfxColor(color));
  auto blob = impl_->text_blobs.GetOrCreate(
      resolved.key, font_size, text,
      [this, typeface = resolved.typeface](std::string_view run,
                                           float size) -> std::shared_ptr<tgfx::TextBlob> {
        // Misses are the only path that needs the scratch string; hits draw the
        // cached TextBlob directly.
        impl_->text_scratch.assign(run);
        const tgfx::Font font(typeface, size);
        return tgfx::TextBlob::MakeFrom(impl_->text_scratch, font);
      });
  if (blob == nullptr) {
    return;
  }
  impl_->canvas->drawTextBlob(std::move(blob), origin.x, origin.y, impl_->paint);
}

void NativeWindow::Save() {
  if (impl_ != nullptr && impl_->canvas != nullptr) {
    (void)impl_->canvas->save();
  }
}

void NativeWindow::Restore() {
  if (impl_ != nullptr && impl_->canvas != nullptr) {
    impl_->canvas->restore();
  }
}

void NativeWindow::ClipRect(const Rect& rect) {
  if (impl_ != nullptr && impl_->canvas != nullptr) {
    impl_->canvas->clipRect(ToTgfxRect(rect));
  }
}

void NativeWindow::EndFrame() {
  if (impl_ == nullptr || impl_->context == nullptr) {
    return;
  }
  auto recording = impl_->context->flush();
  if (recording != nullptr) {
    impl_->context->submit(std::move(recording));
  }
  // Keep the surface and canvas; BeginFrame reuses them until the window size
  // changes. The canvas is cleared at the start of every frame.
}

auto NativeWindow::Width() const noexcept -> int {
  return impl_ == nullptr || impl_->platform == nullptr ? 0 : impl_->platform->Width();
}

auto NativeWindow::Height() const noexcept -> int {
  return impl_ == nullptr || impl_->platform == nullptr ? 0 : impl_->platform->Height();
}

}  // namespace lume
