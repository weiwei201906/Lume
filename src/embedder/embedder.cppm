// Native window and Tgfx surface. This is the embedder layer: it owns the
// platform window, the GPU device/context, and presentation. The rest of Lume
// sees only this small interface.
export module lume.embedder;

import std;
import lume.core;

export namespace lume {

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
  void EndFrame();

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
