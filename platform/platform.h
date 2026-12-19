// Private interface between the platform window adapters and the Tgfx
// embedder. No tgfx header or platform header is included here.
#pragma once

#include <functional>
#include <memory>
#include <string_view>
#include <vector>

namespace lume::detail {

struct RawPointerEvent {
  int action = 0;
  int button = 0;
  float x = 0.0F;
  float y = 0.0F;
};

struct RawKeyEvent {
  int action = 0;
  int code = 0;
  char32_t character = 0;
};

class PlatformWindow {
 public:
  PlatformWindow() = default;
  virtual ~PlatformWindow() = default;

  PlatformWindow(const PlatformWindow&) = delete;
  PlatformWindow& operator=(const PlatformWindow&) = delete;

  virtual auto Create(int width, int height, std::string_view title) -> bool = 0;
  virtual auto PollEvents(std::vector<RawPointerEvent>& events, std::vector<RawKeyEvent>& keys)
      -> bool = 0;
  virtual void Close() = 0;
  virtual auto CreateTgfxWindow() -> std::shared_ptr<tgfx::Window> = 0;
  [[nodiscard]] virtual auto Width() const -> int = 0;
  [[nodiscard]] virtual auto Height() const -> int = 0;

  // Runs a task on the thread that owns the native window, which is the only
  // thread allowed to create the platform's render target (on macOS, AppKit and
  // CGL require the main thread). The embedder uses this for surface creation;
  // adapters whose window thread is the caller's run the task directly. The
  // call is synchronous and the task must have completed before this returns.
  // Runs a task on the thread that owns the native window. macOS AppKit/CGL
  // requires the main thread for window and surface creation; Win32/Linux
  // adapters run the task directly. The task must be synchronous and the
  // caller keeps the platform window alive for its duration.
  virtual void RunOnWindowThread(const std::function<void()>& task) = 0;
};

auto CreatePlatformWindow() -> std::unique_ptr<PlatformWindow>;

// Pumps the native main-thread event queue. Only macOS currently needs this;
// other adapters implement it as a no-op so the UI loop can call it
// unconditionally.
void PumpPlatformMainThread();

}  // namespace lume::detail
