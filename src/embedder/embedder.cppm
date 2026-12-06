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

  auto Create(int width, int height, std::string_view title, std::string_view font_path) -> bool;
  void Close();
  auto PollEvents(std::vector<PointerEvent>& events, std::vector<KeyEvent>& keys) -> bool;
  static void PumpMainThread();

  auto BeginFrame(const Color& clear_color) -> bool;
  void DrawRect(const Rect& rect, Rgba8 color);
  void DrawRRect(const Rect& rect, Rgba8 color, float radius);
  void DrawTextRun(std::string_view text, const Point& origin, float font_size, Rgba8 color,
                   std::string_view font_path = {});
  void Save();
  void Restore();
  void ClipRect(const Rect& rect);
  void EndFrame();

  [[nodiscard]] auto Width() const noexcept -> int;
  [[nodiscard]] auto Height() const noexcept -> int;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace lume
