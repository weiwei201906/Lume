module;

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <glog/logging.h>

#include "tgfx/core/Canvas.h"  // NOLINT(misc-header-include-cycle)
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

#include "text_blob_cache.h"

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

auto LoadTypeface(const std::string& requested_path) -> std::shared_ptr<tgfx::Typeface> {
  if (!requested_path.empty()) {
    if (auto typeface = tgfx::Typeface::MakeFromPath(requested_path)) {
      return typeface;
    }
  }
  for (const std::string_view candidate : kDefaultFontCandidates) {
    if (auto typeface = tgfx::Typeface::MakeFromPath(std::string{candidate})) {
      return typeface;
    }
  }
  return nullptr;
}

}  // namespace

struct NativeWindow::Impl {
  std::unique_ptr<detail::PlatformWindow> platform;
  std::shared_ptr<tgfx::Window> tgfx_window;
  std::shared_ptr<tgfx::Device> device;
  tgfx::Context* context = nullptr;
  std::shared_ptr<tgfx::Surface> surface;
  tgfx::Canvas* canvas = nullptr;
  std::shared_ptr<tgfx::Typeface> typeface;
  // User-selected fonts are loaded once and kept for the window lifetime.
  std::unordered_map<std::string, std::shared_ptr<tgfx::Typeface>> typefaces;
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

  // Replacing the typeface invalidates every shaped blob.
  void SetTypeface(std::shared_ptr<tgfx::Typeface> next) {
    typeface = std::move(next);
    typefaces.clear();
    text_blobs.Clear();
  }

  auto GetTypeface(std::string_view requested_path) -> std::shared_ptr<tgfx::Typeface> {
    if (requested_path.empty()) {
      return typeface;
    }
    const std::string key{requested_path};
    if (const auto cached = typefaces.find(key); cached != typefaces.end()) {
      return cached->second;
    }
    auto loaded = tgfx::Typeface::MakeFromPath(key);
    if (loaded == nullptr) {
      return typeface;
    }
    typefaces.emplace(key, loaded);
    return loaded;
  }
};

NativeWindow::NativeWindow() : impl_(std::make_unique<Impl>()) {}

NativeWindow::~NativeWindow() {
  Close();
}

auto NativeWindow::Create(int width, int height, std::string_view title, std::string_view font_path)
    -> bool {
  impl_->platform = detail::CreatePlatformWindow();
  if (impl_->platform == nullptr || !impl_->platform->Create(width, height, title)) {
    LOG(ERROR) << "platform window creation failed";
    return false;
  }

  impl_->tgfx_window = impl_->platform->CreateTgfxWindow();
  if (impl_->tgfx_window == nullptr) {
    LOG(ERROR) << "tgfx could not create a window for the native handle";
    return false;
  }
  impl_->device = impl_->tgfx_window->getDevice();
  if (impl_->device == nullptr) {
    LOG(ERROR) << "tgfx window returned no device";
    return false;
  }
  impl_->context = impl_->device->lockContext();
  if (impl_->context == nullptr) {
    LOG(ERROR) << "tgfx device could not lock a rendering context";
    return false;
  }
  impl_->raw_pointer_events.reserve(32);
  impl_->raw_key_events.reserve(16);
  impl_->SetTypeface(LoadTypeface(std::string{font_path}));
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
  if (impl_->platform != nullptr) {
    impl_->platform->Close();
  }
  impl_->canvas = nullptr;
  impl_->surface.reset();
  // Shaped blobs belong to the typeface and are released with the window.
  impl_->text_blobs.Clear();
  impl_->text_scratch.clear();
  // The context must be unlocked before the device is released; Tgfx keeps a
  // raw context pointer on the window while the surface is alive.
  impl_->context = nullptr;
  if (impl_->device != nullptr) {
    impl_->device->unlock();
  }
  impl_->device.reset();
  impl_->tgfx_window.reset();
  impl_->platform.reset();
}

auto NativeWindow::BeginFrame(const Color& clear_color) -> bool {
  if (impl_ == nullptr || impl_->context == nullptr || impl_->tgfx_window == nullptr) {
    return false;
  }
  const int width = Width();
  const int height = Height();
  if (impl_->surface == nullptr || width != impl_->surface_width ||
      height != impl_->surface_height) {
    impl_->surface = tgfx::Surface::MakeFrom(impl_->context, impl_->tgfx_window);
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
  if (impl_ == nullptr || impl_->canvas == nullptr || impl_->typeface == nullptr) {
    return;
  }
  const auto typeface = impl_->GetTypeface(font_path);
  if (typeface == nullptr) {
    return;
  }
  impl_->paint.setColor(ToTgfxColor(color));
  auto blob = impl_->text_blobs.GetOrCreate(
      font_path, font_size, text,
      [this, typeface](std::string_view run, float size) -> std::shared_ptr<tgfx::TextBlob> {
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
