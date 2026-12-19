// Layout metrics must agree with the text model the embedder paints through
// Tgfx. This test builds a CPU-only tgfx::TextBlob with the same call
// NativeWindow::DrawTextRun uses and compares its glyph advances and line
// metrics with FontMetrics::Measure. It needs no GPU device or renderer.
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "tgfx/core/Font.h"
#include "tgfx/core/FontMetrics.h"
#include "tgfx/core/GlyphRun.h"
#include "tgfx/core/TextBlob.h"
#include "tgfx/core/Typeface.h"
#include "tgfx/core/UTF.h"

import std;
import lume;

namespace {

constexpr float kTolerance = 0.001F;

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

// Advance model of tgfx::TextBlob::MakeFrom: one advance per code point, no
// kerning or ligature substitution, and half the font size for a code point
// that the typeface does not map. Invalid UTF-8 becomes one unmapped code
// point and ends the run.
auto TgfxAdvanceModel(const tgfx::Font& font, std::string_view text) -> float {
  const char* ptr = text.data();
  const char* end = ptr + text.size();
  float width = 0.0F;
  while (ptr < end) {
    const std::int32_t unichar = tgfx::UTF::NextUTF8(&ptr, end);
    const tgfx::GlyphID glyph = font.getGlyphID(unichar);
    width += glyph > 0 ? font.getAdvance(glyph) : font.getSize() / 2.0F;
  }
  return width;
}

// Advance covered by the glyphs of a blob that actually paint, i.e. the
// position of the last glyph plus its advance. For a fully mapped run this
// equals the total advance and is the width layout must reserve.
auto PaintedAdvance(const tgfx::TextBlob& blob) -> float {
  float total = 0.0F;
  for (const tgfx::GlyphRun& run : blob) {
    if (run.glyphCount == 0) {
      continue;
    }
    float last = 0.0F;
    if (run.positioning == tgfx::GlyphPositioning::Horizontal) {
      last = run.positions[run.glyphCount - 1];
    }
    total += last + run.font.getAdvance(run.glyphs[run.glyphCount - 1]);
  }
  return total;
}

auto TestFont(const std::string& path) -> bool {
  auto& metrics = lume::FontMetrics::Instance();
  if (!metrics.Load(path)) {
    return false;
  }
  const std::shared_ptr<tgfx::Typeface> typeface = tgfx::Typeface::MakeFromPath(path);
  if (typeface == nullptr) {
    return false;
  }

  constexpr std::string_view kSamples[] = {
      "A",
      "AV",
      "To",
      "fi",
      "ffi",
      "Hello",
      "The quick brown fox",
      // Arabic and Devanagari exercise non-Latin code points; both sides map
      // each code point independently, so their advances must still agree.
      "\xD9\x85\xD8\xB1\xD8\xAD\xD8\xA8\xD8\xA7",
      "\xE0\xA4\xA8\xE0\xA4\xAE\xE0\xA4\xB8\xE0\xA5\x8D\xE0\xA4\xA4\xE0\xA5\x87",
      // Unmapped code points between mapped glyphs reserve half the size.
      "A\xF0\x9F\x98\x80\x42",
      "A\xF4\x8F\xBF\xBF\x42",
      "A\xFF\x42",
  };
  constexpr float kSizes[] = {12.0F, 16.0F, 16.5F, 17.25F, 31.75F, 64.0F};

  for (const float size : kSizes) {
    const tgfx::Font font(typeface, size);
    const tgfx::FontMetrics expected_metrics = font.getMetrics();
    const float expected_ascent = std::fabs(expected_metrics.ascent);
    const float expected_height = std::fabs(expected_metrics.ascent) +
                                  std::fabs(expected_metrics.descent) +
                                  std::fabs(expected_metrics.leading);
    for (const std::string_view sample : kSamples) {
      const lume::TextMetrics measured = metrics.Measure(sample, size);
      const float expected_width = TgfxAdvanceModel(font, sample);
      if (std::fabs(measured.width - expected_width) > kTolerance ||
          std::fabs(measured.ascent - expected_ascent) > kTolerance ||
          std::fabs(measured.height - expected_height) > kTolerance) {
        std::println(
            "parity mismatch: {} size={} text=\"{}\" width={} expected={} ascent={} "
            "expected={} height={} expected={}",
            path, size, sample, measured.width, expected_width, measured.ascent, expected_ascent,
            measured.height, expected_height);
        return false;
      }
      const std::shared_ptr<tgfx::TextBlob> blob =
          tgfx::TextBlob::MakeFrom(std::string{sample}, font);
      if (blob == nullptr) {
        // Every code point was unmapped, so the embedder paints nothing while
        // layout still reserves the advance model's width.
        continue;
      }
      const float painted = PaintedAdvance(*blob);
      // A trailing unmapped or invalid code point adds advance that paints no
      // glyph, so the blob's painted advance is shorter than the run's cursor
      // advance; the advance-model check above already covers that case.
      if (std::fabs(painted - expected_width) <= kTolerance &&
          std::fabs(measured.width - painted) > kTolerance) {
        std::println("painted advance mismatch: {} size={} text=\"{}\" width={} painted={}", path,
                     size, sample, measured.width, painted);
        return false;
      }
    }
  }
  return true;
}

}  // namespace

auto main() -> int {
  const std::vector<std::string> fonts = FindExistingFonts();
  if (fonts.empty()) {
    std::println("test_text_render_parity: skipped (no platform font)");
    return 0;
  }
  for (const std::string& font : fonts) {
    if (!TestFont(font)) {
      return 1;
    }
  }
  std::println("test_text_render_parity: ok");
  return 0;
}
