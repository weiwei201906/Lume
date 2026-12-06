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

// Top-aligned text uses the font ascent as its baseline. Centered text places
// the measured line box in the middle of the available height first, then adds
// the ascent. All widgets use these helpers so baseline placement has one
// definition.
[[nodiscard]] inline auto TopTextBaseline(const TextMetrics& metrics) noexcept -> float {
  return metrics.ascent;
}

[[nodiscard]] inline auto CenteredTextBaseline(const TextMetrics& metrics,
                                               float box_height) noexcept -> float {
  if (box_height <= 0.0F) {
    return metrics.ascent;
  }
  return (box_height - metrics.height) * 0.5F + metrics.ascent;
}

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
