// CPU-side font metrics for layout and text measurement. This module uses
// FreeType directly; Tgfx remains confined to the embedder.
export module lume.text;

import std;

export namespace lume {

struct TextMetrics {
  float width = 0.0F;
  float height = 0.0F;
  float ascent = 0.0F;
};

class FontMetrics {
 public:
  static auto Instance() -> FontMetrics&;

  ~FontMetrics();

  FontMetrics(const FontMetrics&) = delete;
  FontMetrics& operator=(const FontMetrics&) = delete;

  // Loads a TTF/OTF face. An empty path tries the platform's usual fonts.
  auto Load(std::string_view path) -> bool;

  [[nodiscard]] auto IsLoaded() const noexcept -> bool;

  // Measures one line. The result is in logical pixels.
  [[nodiscard]] auto Measure(std::string_view text, float font_size) -> TextMetrics;

 private:
  FontMetrics();

  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace lume
