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
  // Diagnostic bounds for the (face, float font size, text) metrics cache.
  static constexpr std::size_t kMaxCacheEntries = 4096;
  static constexpr std::size_t kMaxCacheBytes = 128 * 1024;
  static constexpr std::size_t kMaxTextBytes = 4096;

  static auto Instance() -> FontMetrics&;

  ~FontMetrics();

  FontMetrics(const FontMetrics&) = delete;
  FontMetrics& operator=(const FontMetrics&) = delete;

  // Loads a TTF/OTF face and selects it as the default measurement face. An
  // empty path tries the platform's usual fonts and keeps the current default
  // when one is already selected. An invalid path leaves the current default
  // face intact and returns false. Faces are cached per path, so reloading or
  // re-selecting a path does not read the file again.
  auto Load(std::string_view path) -> bool;

  [[nodiscard]] auto IsLoaded() const noexcept -> bool;

  // Measures one line with the default face. The result is in logical DIPs
  // (96 DPI units), the same space as layout and the requested font size; the
  // embedder's canvas DPI scale maps it to physical pixels when painting.
  // Advances follow the embedder's Tgfx text model: one glyph advance per code
  // point, no kerning or ligature substitution, and half the font size for an
  // unmapped code point. The requested float size is used without truncation,
  // matching the logical size the embedder shapes at.
  [[nodiscard]] auto Measure(std::string_view text, float font_size) -> TextMetrics;

  // Measures one line with an explicit font path. An empty path selects the
  // default face. A non-empty path is loaded and cached on demand; if it cannot
  // be loaded, measurement falls back to the default face (or to fallback
  // metrics when no default exists). This overload never changes the default.
  [[nodiscard]] auto Measure(std::string_view text, float font_size, std::string_view font_path)
      -> TextMetrics;

  // Diagnostics for tests and benchmarks.
  [[nodiscard]] auto FaceLoadCount() const noexcept -> std::size_t;
  [[nodiscard]] auto FaceLoadAttempts() const noexcept -> std::size_t;
  [[nodiscard]] auto CacheEntries() const noexcept -> std::size_t;
  [[nodiscard]] auto CacheBytes() const noexcept -> std::size_t;
  // Cumulative cacheable lookup outcomes. Invalid sizes and runs longer than
  // kMaxTextBytes bypass the cache and count as neither.
  [[nodiscard]] auto CacheHits() const noexcept -> std::size_t;
  [[nodiscard]] auto CacheMisses() const noexcept -> std::size_t;

  // Monotonic counter of default-face changes. It advances whenever Load()
  // selects a different default face, including the transition from fallback
  // metrics (no face loaded) to a loaded face. Widgets that cache measurements
  // store this value and re-measure when it changes, so a new default face
  // invalidates their cached metrics without a per-frame lookup. Loading the
  // already-selected default or a failed path leaves it unchanged.
  [[nodiscard]] auto Generation() const noexcept -> std::uint64_t;

 private:
  FontMetrics();

  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace lume
