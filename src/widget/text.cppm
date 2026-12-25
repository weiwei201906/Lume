// Text widget. Measurement goes through FreeType; layout goes through Taitank.
export module lume.widget.text;

import std;
import lume.core;
import lume.render;
import lume.text;
import lume.widget;

export namespace lume {

class Text : public Widget {
 public:
  explicit Text(std::string text, float font_size = 18.0F,
                Color color = Color::FromRgba8(235, 238, 245), std::string font_path = {});
  auto SetText(std::string text) -> Text&;
  auto SetColor(const Color& color) -> Text&;
  auto SetFontPath(std::string font_path) -> Text&;
  // Font size feeds the text measure function, so it invalidates layout.
  auto SetFontSize(float font_size) -> Text&;

  // RTTI-free reconciliation identity for Text; see Widget::TypeId().
  [[nodiscard]] auto TypeId() const noexcept -> const void* override;

  [[nodiscard]] static auto Build(Widget::Options options = {}) -> std::shared_ptr<Text>;

  [[nodiscard]] auto Value() const noexcept -> const std::string& {
    return text_;
  }

  // Text metrics cache diagnostics for tests and benchmarks. A hit is a
  // layout or paint that reused the cached TextMetrics without calling
  // FontMetrics (and so without hashing the string); a miss recomputed them.
  // Cumulative for this widget until it is destroyed.
  [[nodiscard]] auto MetricsCacheHits() const noexcept -> std::size_t {
    return metrics_cache_hits_;
  }

  [[nodiscard]] auto MetricsCacheMisses() const noexcept -> std::size_t {
    return metrics_cache_misses_;
  }

 protected:
  void UpdateFrom(const Widget& next) override;
  void Paint(PaintContext& context) const override;
  void CollectSemantics(SemanticsNode& node) const override;
  auto Measure(float max_width, float max_height) const -> Size;

 private:
  // Returns the cached metrics for the current (text_, font_size_, font_path_)
  // and the default font generation, measuring only on a miss. Every setter
  // that feeds measurement invalidates the cache; a default-face change is
  // detected lazily through FontMetrics::Generation(), so Paint and Measure
  // never call FontMetrics on a hit and never hash the text per frame.
  [[nodiscard]] auto CachedMetrics() const -> const TextMetrics&;

  void InvalidateMetrics() noexcept {
    metrics_valid_ = false;
  }

  std::string text_;
  std::string font_path_;
  float font_size_;
  Color color_;
  mutable TextMetrics metrics_;
  mutable std::uint64_t metrics_generation_ = 0;
  mutable std::size_t metrics_cache_hits_ = 0;
  mutable std::size_t metrics_cache_misses_ = 0;
  mutable bool metrics_valid_ = false;
};

}  // namespace lume
