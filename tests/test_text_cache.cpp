// Text keeps its measured TextMetrics cached per (text, font size, font path)
// and default-font generation. Layout and paint reuse that cache, so painting
// an unchanged Text does not call FontMetrics::Measure or hash its string.
// Setters invalidate only when the measurement inputs change, reconciliation
// refreshes the cache through UpdateFrom, and selecting a new default face
// invalidates it lazily through FontMetrics::Generation().
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "test_support.h"

import std;
import lume;

namespace {

using Options = lume::Widget::Options;

auto Measured(std::string_view text, float font_size, std::string_view font_path = {})
    -> lume::TextMetrics {
  return lume::FontMetrics::Instance().Measure(text, font_size, font_path);
}

// A Column with start alignment keeps the Text at its natural measured size, so
// Bounds() can be compared directly with FontMetrics::Measure().
auto MakeRoot(const std::shared_ptr<lume::Text>& text) -> std::shared_ptr<lume::Column> {
  auto root = lume::Column::Build(Options()
                                      .WithWidth(400.0F)
                                      .WithHeight(200.0F)
                                      .WithAlignItems(lume::AlignItems::kStart)
                                      .WithChildren(lume::Children(text)));
  root->Layout(400.0F, 200.0F);
  return root;
}

auto MakeFrame() -> lume::Frame {
  lume::Frame frame;
  frame.viewport = {400.0F, 200.0F};
  frame.commands.reserve(8);
  return frame;
}

// Taitank rounds every layout dimension to the integer pixel grid, so a Text's
// Bounds() is its FontMetrics height/width rounded to the nearest whole pixel.
// Compare within one pixel instead of against the unrounded metrics.
auto PixelEqual(float actual, float expected) -> bool {
  return std::fabs(actual - expected) <= 1.0F;
}

// Paints one frame and returns the single text command, or nullptr when the
// paint did not produce exactly one text command.
auto PaintOnce(lume::Frame& frame, const std::shared_ptr<lume::Text>& text)
    -> const lume::RenderCommand* {
  frame.commands.clear();
  frame.text_used = 0;
  {
    lume::PaintContext context(frame);
    text->PaintTree(context);
  }
  if (frame.commands.size() != 1 || frame.commands.front().type != lume::RenderCommandType::kText) {
    return nullptr;
  }
  return &frame.commands.front();
}

auto FindExistingFonts() -> std::vector<std::string> {
  std::vector<std::string> fonts;
  for (const std::string_view candidate : lume::kDefaultFontCandidates) {
    std::error_code error;
    const bool exists =
        std::filesystem::exists(std::filesystem::path{std::string{candidate}}, error);
    if (exists && !error) {
      fonts.emplace_back(candidate);
    }
  }
  return fonts;
}

// Text::MarkNeedsLayout is protected; this subclass exposes it through a
// test-only method so the default-face case can force the measuring layout pass
// that a styling change would normally trigger.
class RefreshableText : public lume::Text {
 public:
  explicit RefreshableText(std::string text, float font_size)
      : lume::Text(std::move(text), font_size) {}

  void RefreshLayout() {
    MarkNeedsLayout();
  }
};

LUME_TEST(unchanged_paints_use_cached_metrics) {
  auto& font_metrics = lume::FontMetrics::Instance();
  (void)font_metrics.Load("");
  auto text = lume::Text::Build(Options().WithText("cached label").WithFontSize(19.5F));
  LUME_CHECK_EQ(text->MetricsCacheMisses(), std::size_t{0});
  LUME_CHECK_EQ(text->MetricsCacheHits(), std::size_t{0});

  auto root = MakeRoot(text);
  const lume::TextMetrics expected = Measured("cached label", 19.5F, "");
  LUME_CHECK_EQ(text->MetricsCacheMisses(), std::size_t{1});
  LUME_CHECK_EQ(text->MetricsCacheHits(), std::size_t{0});
  LUME_CHECK(PixelEqual(text->Bounds().Width(), expected.width));
  LUME_CHECK(PixelEqual(text->Bounds().Height(), expected.height));

  // Snapshot after the expected measurement: unchanged paints must not move
  // FontMetrics' own lookup counters, which is only possible if they do not
  // call Measure at all.
  const std::size_t font_hits = font_metrics.CacheHits();
  const std::size_t font_misses = font_metrics.CacheMisses();
  lume::Frame frame = MakeFrame();
  for (int index = 0; index < 6; ++index) {
    const lume::RenderCommand* command = PaintOnce(frame, text);
    LUME_CHECK(command != nullptr);
    if (command == nullptr) {
      return;
    }
    LUME_CHECK_EQ(command->text, std::string_view{"cached label"});
    LUME_CHECK_EQ(command->font_size, 19.5F);
    LUME_CHECK_EQ(command->rect.left, text->Bounds().left);
    LUME_CHECK_EQ(command->rect.top, text->Bounds().top + lume::TopTextBaseline(expected));
  }
  LUME_CHECK_EQ(text->MetricsCacheMisses(), std::size_t{1});
  LUME_CHECK_EQ(text->MetricsCacheHits(), std::size_t{6});
  LUME_CHECK_EQ(font_metrics.CacheHits(), font_hits);
  LUME_CHECK_EQ(font_metrics.CacheMisses(), font_misses);

  // A later layout pass that re-runs the measure function reuses the same
  // cached metrics as well.
  root->Layout(399.0F, 200.0F);
  LUME_CHECK_EQ(text->MetricsCacheMisses(), std::size_t{1});
}

LUME_TEST(setters_invalidate_metrics_only_on_change) {
  (void)lume::FontMetrics::Instance().Load("");
  auto text = lume::Text::Build(Options().WithText("alpha").WithFontSize(18.0F));
  auto root = MakeRoot(text);
  const lume::TextMetrics alpha = Measured("alpha", 18.0F, "");
  LUME_CHECK_EQ(text->MetricsCacheMisses(), std::size_t{1});
  LUME_CHECK(PixelEqual(text->Bounds().Width(), alpha.width));
  lume::Frame frame = MakeFrame();

  // Colour is not a measurement input: repainting after SetColor is a cache hit.
  text->SetColor(lume::Color::FromRgba8(255, 0, 0));
  text->SetColor(lume::Color::FromRgba8(0, 255, 0));
  LUME_CHECK(PaintOnce(frame, text) != nullptr);
  LUME_CHECK_EQ(text->MetricsCacheMisses(), std::size_t{1});
  LUME_CHECK_EQ(text->MetricsCacheHits(), std::size_t{1});

  // Setting the same measurement inputs keeps the cache.
  text->SetText("alpha");
  text->SetFontSize(18.0F);
  text->SetFontPath("");
  LUME_CHECK(PaintOnce(frame, text) != nullptr);
  LUME_CHECK_EQ(text->MetricsCacheMisses(), std::size_t{1});
  LUME_CHECK_EQ(text->MetricsCacheHits(), std::size_t{2});

  // SetText invalidates; the next layout re-measures and the next paint is a
  // hit on that fresh entry.
  text->SetText("a much longer piece of text");
  root->Layout(400.0F, 200.0F);
  LUME_CHECK_EQ(text->MetricsCacheMisses(), std::size_t{2});
  const lume::TextMetrics longer = Measured("a much longer piece of text", 18.0F, "");
  LUME_CHECK(PixelEqual(text->Bounds().Width(), longer.width));
  LUME_CHECK(text->Bounds().Width() > alpha.width);
  const lume::RenderCommand* after_text = PaintOnce(frame, text);
  LUME_CHECK(after_text != nullptr);
  if (after_text != nullptr) {
    LUME_CHECK_EQ(after_text->text, std::string_view{"a much longer piece of text"});
    LUME_CHECK_EQ(after_text->rect.top, text->Bounds().top + lume::TopTextBaseline(longer));
  }
  LUME_CHECK_EQ(text->MetricsCacheMisses(), std::size_t{2});
  LUME_CHECK_EQ(text->MetricsCacheHits(), std::size_t{3});

  // SetFontSize invalidates; both the measured height and the cached metrics
  // follow the new size.
  const float old_height = text->Bounds().Height();
  text->SetFontSize(30.0F);
  root->Layout(400.0F, 200.0F);
  LUME_CHECK_EQ(text->MetricsCacheMisses(), std::size_t{3});
  const lume::TextMetrics resized = Measured("a much longer piece of text", 30.0F, "");
  LUME_CHECK(PixelEqual(text->Bounds().Height(), resized.height));
  LUME_CHECK(text->Bounds().Height() > old_height);

  // SetFontPath invalidates even though a missing explicit path falls back to
  // the default face and so yields the same numbers as the default.
  text->SetFontPath("/fonts/missing-text-cache-test.ttf");
  root->Layout(400.0F, 200.0F);
  LUME_CHECK_EQ(text->MetricsCacheMisses(), std::size_t{4});
  const lume::TextMetrics fallback =
      Measured("a much longer piece of text", 30.0F, "/fonts/missing-text-cache-test.ttf");
  LUME_CHECK(PixelEqual(text->Bounds().Width(), fallback.width));
  LUME_CHECK(PixelEqual(text->Bounds().Height(), fallback.height));
  const lume::RenderCommand* after_path = PaintOnce(frame, text);
  LUME_CHECK(after_path != nullptr);
  if (after_path != nullptr) {
    LUME_CHECK_EQ(after_path->font_path, std::string_view{"/fonts/missing-text-cache-test.ttf"});
    LUME_CHECK_EQ(after_path->rect.top, text->Bounds().top + lume::TopTextBaseline(fallback));
  }
  LUME_CHECK_EQ(text->MetricsCacheMisses(), std::size_t{4});
  LUME_CHECK_EQ(text->MetricsCacheHits(), std::size_t{4});
}

LUME_TEST(reconciliation_refreshes_metrics_cache) {
  (void)lume::FontMetrics::Instance().Load("");
  // Start alignment keeps the Text at its natural measured width instead of
  // the default cross-axis stretch.
  auto parent = lume::Column::Build(
      Options().WithWidth(400.0F).WithHeight(200.0F).WithAlignItems(lume::AlignItems::kStart));
  auto first = lume::Text::Build(Options().WithText("first").WithFontSize(12.0F));
  parent->AddChild(first);
  parent->Layout(400.0F, 200.0F);
  LUME_CHECK_EQ(first->MetricsCacheMisses(), std::size_t{1});
  lume::Frame frame = MakeFrame();
  LUME_CHECK(PaintOnce(frame, first) != nullptr);
  LUME_CHECK_EQ(first->MetricsCacheHits(), std::size_t{1});

  // Reconciling an identical configuration keeps the retained Text and its
  // cached metrics.
  parent->ReconcileChildren(
      lume::Children(lume::Text::Build(Options().WithText("first").WithFontSize(12.0F))));
  LUME_CHECK_EQ(parent->Children().size(), std::size_t{1});
  LUME_CHECK(parent->Children().front() == first);
  parent->Layout(400.0F, 200.0F);
  LUME_CHECK(PaintOnce(frame, first) != nullptr);
  LUME_CHECK_EQ(first->MetricsCacheMisses(), std::size_t{1});
  LUME_CHECK_EQ(first->MetricsCacheHits(), std::size_t{2});

  // UpdateFrom copies the new text and font size through the setters, which
  // invalidate the cache; the next layout re-measures the new configuration.
  parent->ReconcileChildren(lume::Children(
      lume::Text::Build(Options().WithText("second label").WithFontSize(24.0F))));
  LUME_CHECK_EQ(parent->Children().size(), std::size_t{1});
  LUME_CHECK(parent->Children().front() == first);
  LUME_CHECK_EQ(first->Value(), std::string{"second label"});
  parent->Layout(400.0F, 200.0F);
  LUME_CHECK_EQ(first->MetricsCacheMisses(), std::size_t{2});
  const lume::TextMetrics expected = Measured("second label", 24.0F, "");
  LUME_CHECK(PixelEqual(first->Bounds().Width(), expected.width));
  LUME_CHECK(PixelEqual(first->Bounds().Height(), expected.height));
  const lume::RenderCommand* command = PaintOnce(frame, first);
  LUME_CHECK(command != nullptr);
  if (command != nullptr) {
    LUME_CHECK_EQ(command->text, std::string_view{"second label"});
    LUME_CHECK_EQ(command->font_size, 24.0F);
    LUME_CHECK_EQ(command->rect.top, first->Bounds().top + lume::TopTextBaseline(expected));
  }
  LUME_CHECK_EQ(first->MetricsCacheMisses(), std::size_t{2});
  LUME_CHECK_EQ(first->MetricsCacheHits(), std::size_t{3});
}

LUME_TEST(default_face_change_invalidates_cached_metrics) {
  auto& font_metrics = lume::FontMetrics::Instance();
  const std::vector<std::string> fonts = FindExistingFonts();
  if (fonts.size() < 2) {
    return;  // Needs two available faces to switch the default between.
  }
  if (!font_metrics.Load(fonts.at(0))) {
    return;
  }
  auto text = std::make_shared<RefreshableText>("face generation", 21.0F);
  auto root = MakeRoot(text);
  LUME_CHECK_EQ(text->MetricsCacheMisses(), std::size_t{1});
  const lume::TextMetrics first_metrics = Measured("face generation", 21.0F, "");
  LUME_CHECK(PixelEqual(text->Bounds().Width(), first_metrics.width));
  LUME_CHECK(PixelEqual(text->Bounds().Height(), first_metrics.height));
  lume::Frame frame = MakeFrame();
  LUME_CHECK(PaintOnce(frame, text) != nullptr);
  LUME_CHECK_EQ(text->MetricsCacheHits(), std::size_t{1});

  // Selecting the current default again does not change the generation and
  // keeps the cache warm.
  const std::uint64_t generation = font_metrics.Generation();
  LUME_CHECK(font_metrics.Load(fonts.at(0)));
  LUME_CHECK_EQ(font_metrics.Generation(), generation);
  LUME_CHECK(PaintOnce(frame, text) != nullptr);
  LUME_CHECK_EQ(text->MetricsCacheMisses(), std::size_t{1});
  LUME_CHECK_EQ(text->MetricsCacheHits(), std::size_t{2});

  // A new default face advances the generation. The next measure call notices
  // and recomputes metrics. An unchanged tree's Layout is the O(1) fast path
  // and does not measure anything, so mark the Text for layout first.
  LUME_CHECK(font_metrics.Load(fonts.at(1)));
  LUME_CHECK(font_metrics.Generation() > generation);
  text->RefreshLayout();
  root->Layout(400.0F, 200.0F);
  LUME_CHECK_EQ(text->MetricsCacheMisses(), std::size_t{2});
  const lume::TextMetrics second_metrics = Measured("face generation", 21.0F, "");
  LUME_CHECK(PixelEqual(text->Bounds().Width(), second_metrics.width));
  LUME_CHECK(PixelEqual(text->Bounds().Height(), second_metrics.height));
  const lume::RenderCommand* command = PaintOnce(frame, text);
  LUME_CHECK(command != nullptr);
  if (command != nullptr) {
    LUME_CHECK_EQ(command->rect.top, text->Bounds().top + lume::TopTextBaseline(second_metrics));
  }
  LUME_CHECK_EQ(text->MetricsCacheHits(), std::size_t{3});

  // Paint alone also detects a default-face change (for example when layout
  // was skipped): it re-measures and paints with the new ascent instead of the
  // stale cached value.
  LUME_CHECK(font_metrics.Load(fonts.at(0)));
  const lume::RenderCommand* repainted = PaintOnce(frame, text);
  LUME_CHECK(repainted != nullptr);
  LUME_CHECK_EQ(text->MetricsCacheMisses(), std::size_t{3});
  LUME_CHECK_EQ(text->MetricsCacheHits(), std::size_t{3});
  const lume::TextMetrics back_metrics = Measured("face generation", 21.0F, "");
  if (repainted != nullptr) {
    LUME_CHECK_EQ(repainted->rect.top,
                  text->Bounds().top + lume::TopTextBaseline(back_metrics));
  }
}

}  // namespace

auto main() -> int {
  return lume::test::RunAll();
}
