// Native window and Tgfx surface. This is the embedder layer: it owns the
// platform window, the GPU device/context, and frame replay/submit. The rest
// of Lume sees only this small interface.
export module lume.embedder;

import std;
import lume.core;

export namespace lume {

// Why a backend frame operation failed. Replay and submit are the fallible
// steps between recording a frame and handing its GPU work to the device;
// codes stay coarse so backends can map native errors without leaking them
// through the framework interface.
enum class BackendErrorCode : std::uint8_t {
  kOk = 0,
  // The window, surface, GPU context, or frame state was not usable.
  kNotReady,
  // The frame could not be begun or replay produced no GPU work to submit.
  kReplayFailed,
  // The backend rejected or failed to submit the replayed frame.
  kSubmitFailed,
};

// Outcome of a backend frame operation. A default-constructed status is
// success. A failure carries a coarse code and a human-readable message
// suitable for logs and the engine's kError event.
struct BackendStatus {
  BackendErrorCode error = BackendErrorCode::kOk;
  std::string message;

  [[nodiscard]] auto Ok() const noexcept -> bool {
    return error == BackendErrorCode::kOk;
  }

  [[nodiscard]] auto ErrorCode() const noexcept -> BackendErrorCode {
    return error;
  }

  [[nodiscard]] auto Message() const noexcept -> std::string_view {
    return message;
  }

  [[nodiscard]] explicit operator bool() const noexcept {
    return Ok();
  }

  [[nodiscard]] static auto Success() -> BackendStatus {
    return {};
  }

  [[nodiscard]] static auto Failure(BackendErrorCode code, std::string text) -> BackendStatus {
    return BackendStatus{code, std::move(text)};
  }
};

[[nodiscard]] constexpr auto BackendErrorCodeName(BackendErrorCode code) noexcept
    -> std::string_view {
  switch (code) {
    case BackendErrorCode::kOk:
      return "ok";
    case BackendErrorCode::kNotReady:
      return "not_ready";
    case BackendErrorCode::kReplayFailed:
      return "replay_failed";
    case BackendErrorCode::kSubmitFailed:
      return "submit_failed";
  }
  return "unknown";
}

class NativeWindow {
 public:
  NativeWindow();
  ~NativeWindow();

  NativeWindow(const NativeWindow&) = delete;
  NativeWindow& operator=(const NativeWindow&) = delete;

  // Creates the platform window and its GPU surface. `width` and `height` are
  // logical DIPs (96 DPI units); the platform adapter and DPI scale map them to
  // the physical client area. Width()/Height() report that physical size.
  auto Create(int width, int height, std::string_view title, std::string_view font_path) -> bool;
  void Close();
  // Returns pointer coordinates in logical DIPs: platform adapters report
  // physical client pixels, and this call divides by DpiScale().
  auto PollEvents(std::vector<PointerEvent>& events, std::vector<KeyEvent>& keys) -> bool;
  static void PumpMainThread();

  // All paint and clip coordinates, including font sizes, are logical DIPs.
  // BeginFrame applies DpiScale() to the canvas so they rasterize at the
  // physical surface resolution; EndFrame restores the canvas scale.
  auto BeginFrame(const Color& clear_color) -> bool;
  void DrawRect(const Rect& rect, Rgba8 color);
  void DrawRRect(const Rect& rect, Rgba8 color, float radius);
  void DrawTextRun(std::string_view text, const Point& origin, float font_size, Rgba8 color,
                   std::string_view font_path = {});
  void Save();
  void Restore();
  void ClipRect(const Rect& rect);
  // Restores the canvas scale, flushes the recorded drawing and submits it to
  // the GPU. Returns success once that GPU work has been submitted, or a
  // failure when the frame was not begun, the window/context is not ready,
  // replay produced no GPU work, or the backend rejected the submit.
  //
  // This is a replay/submit barrier, not a display or vsync fence: success
  // means the backend accepted the frame, not that it reached the screen. A
  // failed status must be treated as fatal by the caller (RenderThread fails
  // the engine and Application returns nonzero rather than reporting the
  // frame as completed).
  [[nodiscard]] auto EndFrame() -> BackendStatus;

  // Physical client area in device pixels (the render target size).
  [[nodiscard]] auto Width() const noexcept -> int;
  [[nodiscard]] auto Height() const noexcept -> int;
  // Physical device pixels per logical DIP: 1.0 at 100%, 1.5 at 150%, 2.0 at
  // 200%. Mirrors the native window and is always finite and positive.
  [[nodiscard]] auto DpiScale() const noexcept -> float;
  // Logical DIP viewport: Width()/Height() divided by DpiScale().
  [[nodiscard]] auto LogicalWidth() const noexcept -> float;
  [[nodiscard]] auto LogicalHeight() const noexcept -> float;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace lume
