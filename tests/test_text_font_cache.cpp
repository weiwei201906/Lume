// Font metrics robustness and caching: per-path faces, invalid path handling,
// explicit-path measurement, invalid size rejection, and bounded metric caches.
// Font-dependent checks run only when a platform font candidate exists.
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "bench_alloc.h"
#include "text/font_size.h"

import std;
import lume;

namespace {

constexpr std::string_view kProbe = "The quick brown fox jumps 0123456789";
constexpr std::string_view kMissingFont = "Z:/lume-test/definitely-missing-font.ttf";
constexpr std::string_view kMissingFont2 = "Z:/lume-test/another-missing-font.ttf";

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

auto SameMetrics(const lume::TextMetrics& left, const lume::TextMetrics& right) -> bool {
  return left.width == right.width && left.height == right.height && left.ascent == right.ascent;
}

auto FiniteMetrics(const lume::TextMetrics& metrics) -> bool {
  return std::isfinite(metrics.width) && std::isfinite(metrics.height) &&
         std::isfinite(metrics.ascent) && metrics.width >= 0.0F && metrics.height >= 0.0F &&
         metrics.ascent >= 0.0F;
}

// An invalid Load path must not destroy the default face it replaces, and a
// failed explicit measurement must fall back to the default without changing it.
auto TestInvalidPathKeepsDefault() -> bool {
  auto& metrics = lume::FontMetrics::Instance();
  if (!metrics.IsLoaded()) {
    return true;
  }
  const lume::TextMetrics before = metrics.Measure(kProbe, 20.0F);
  if (before.width <= 0.0F || before.height <= 0.0F) {
    return false;
  }
  const std::size_t loads = metrics.FaceLoadCount();
  const std::size_t attempts = metrics.FaceLoadAttempts();

  if (metrics.Load(kMissingFont)) {
    return false;
  }
  if (!metrics.IsLoaded() || metrics.FaceLoadCount() != loads ||
      metrics.FaceLoadAttempts() != attempts + 1) {
    return false;
  }
  if (!SameMetrics(metrics.Measure(kProbe, 20.0F), before)) {
    return false;
  }

  // Explicit measurement with an invalid path falls back to the default and
  // loads (and negative-caches) the missing path once.
  const std::size_t attempts_before_explicit = metrics.FaceLoadAttempts();
  if (!SameMetrics(metrics.Measure(kProbe, 20.0F, kMissingFont2), before)) {
    return false;
  }
  if (metrics.FaceLoadAttempts() != attempts_before_explicit + 1) {
    return false;
  }
  if (!SameMetrics(metrics.Measure(kProbe, 20.0F, kMissingFont2), before) ||
      metrics.FaceLoadAttempts() != attempts_before_explicit + 1) {
    return false;
  }
  return SameMetrics(metrics.Measure(kProbe, 20.0F), before);
}

// Two available system fonts: explicit paths get their own cached face, an
// explicit path never changes the default, and switching the default reuses the
// already loaded face.
auto TestTwoAvailableFonts() -> bool {
  auto& metrics = lume::FontMetrics::Instance();
  const std::vector<std::string> fonts = FindExistingFonts();
  if (fonts.empty()) {
    return true;
  }
  const std::string& font_a = fonts.at(0);
  if (!metrics.Load(font_a)) {
    return false;
  }
  const lume::TextMetrics default_a = metrics.Measure(kProbe, 32.0F);
  if (default_a.width <= 0.0F || default_a.height <= 0.0F) {
    return false;
  }
  const std::size_t loads = metrics.FaceLoadCount();
  if (!SameMetrics(default_a, metrics.Measure(kProbe, 32.0F, font_a)) ||
      metrics.FaceLoadCount() != loads) {
    return false;
  }
  if (fonts.size() < 2) {
    return true;
  }
  const std::string& font_b = fonts.at(1);

  // The second font is loaded on demand by the explicit overload.
  const lume::TextMetrics explicit_b = metrics.Measure(kProbe, 32.0F, font_b);
  if (explicit_b.width <= 0.0F || explicit_b.height <= 0.0F ||
      metrics.FaceLoadCount() != loads + 1) {
    return false;
  }
  // The default is unchanged, and repeated explicit measurements hit the cache.
  if (!SameMetrics(metrics.Measure(kProbe, 32.0F), default_a)) {
    return false;
  }
  const std::size_t attempts = metrics.FaceLoadAttempts();
  if (!SameMetrics(metrics.Measure(kProbe, 32.0F, font_b), explicit_b) ||
      metrics.FaceLoadAttempts() != attempts) {
    return false;
  }

  // Selecting the second font as the default does not reload it.
  const std::size_t loads_before_switch = metrics.FaceLoadCount();
  if (!metrics.Load(font_b) || metrics.FaceLoadCount() != loads_before_switch) {
    return false;
  }
  const lume::TextMetrics default_b = metrics.Measure(kProbe, 32.0F);
  if (!SameMetrics(default_b, explicit_b)) {
    return false;
  }
  // Fonts with different advances must produce different default metrics after
  // the switch; identical-metric fonts still satisfy the same-face checks.
  if (default_a.width != explicit_b.width && default_b.width == default_a.width) {
    return false;
  }
  // Load("") must keep the selected default instead of switching back to the
  // first platform candidate. Text used to call Load("") on every paint, which
  // made the default (and Button/TextField metrics) depend on paint order.
  const std::size_t loads_before_empty = metrics.FaceLoadCount();
  if (!metrics.Load("") || metrics.FaceLoadCount() != loads_before_empty ||
      !SameMetrics(metrics.Measure(kProbe, 32.0F), explicit_b)) {
    return false;
  }
  return metrics.Load(font_b) && metrics.FaceLoadCount() == loads_before_switch;
}

// Non-finite and out-of-range sizes are rejected before FreeType and the cache.
// They produce finite, repeatable fallback metrics and never load a font.
auto TestInvalidSizes() -> bool {
  auto& metrics = lume::FontMetrics::Instance();
  const std::array<float, 8> invalid_sizes = {
      std::numeric_limits<float>::quiet_NaN(),
      std::numeric_limits<float>::infinity(),
      -std::numeric_limits<float>::infinity(),
      1.0e20F,
      0.0F,
      -1.0F,
      0.5F,
      4097.0F,
  };
  const std::size_t entries = metrics.CacheEntries();
  const std::size_t bytes = metrics.CacheBytes();
  const std::size_t attempts = metrics.FaceLoadAttempts();
  for (const float size : invalid_sizes) {
    const lume::TextMetrics first = metrics.Measure("Invalid size", size);
    const lume::TextMetrics second = metrics.Measure("Invalid size", size);
    if (!FiniteMetrics(first) || !SameMetrics(first, second)) {
      return false;
    }
    const lume::TextMetrics explicit_first = metrics.Measure("Invalid size", size, kMissingFont2);
    const lume::TextMetrics explicit_second = metrics.Measure("Invalid size", size, kMissingFont2);
    if (!FiniteMetrics(explicit_first) || !SameMetrics(explicit_first, explicit_second)) {
      return false;
    }
  }
  if (metrics.CacheEntries() != entries || metrics.CacheBytes() != bytes ||
      metrics.FaceLoadAttempts() != attempts) {
    return false;
  }

  if (!metrics.IsLoaded()) {
    return true;
  }
  // The bounds themselves are valid sizes and must be finite.
  for (const float size : {lume::kMinFontSize, lume::kMaxFontSize}) {
    const lume::TextMetrics first = metrics.Measure("A", size);
    if (!FiniteMetrics(first) || !SameMetrics(first, metrics.Measure("A", size))) {
      return false;
    }
  }
  // A valid size is cached; the invalid sizes above did not create entries.
  return metrics.CacheEntries() > entries;
}

// Builds a unique run of exactly `size` bytes. Four-byte UTF-8 code points make
// the byte bound reachable with a quarter as many glyph lookups as ASCII would
// need; the leading index keeps every run distinct.
auto MakeRun(std::size_t index, std::size_t size) -> std::string {
  std::string run = std::to_string(index) + ":";
  constexpr std::string_view kWideGlyph = "\xF0\x9F\x98\x80";
  while (run.size() + kWideGlyph.size() <= size) {
    run.append(kWideGlyph);
  }
  run.resize(size, 'm');
  return run;
}

// Strings longer than kMaxTextBytes are measured but not retained, so one huge
// run cannot evict the hot set.
auto TestHugeStringsNotCached() -> bool {
  auto& metrics = lume::FontMetrics::Instance();
  if (!metrics.IsLoaded()) {
    return true;
  }
  const std::string huge = MakeRun(0, std::size_t{8} * 1024);
  const std::size_t entries = metrics.CacheEntries();
  const std::size_t bytes = metrics.CacheBytes();
  const lume::TextMetrics first = metrics.Measure(huge, 16.0F);
  const lume::TextMetrics second = metrics.Measure(huge, 16.0F);
  if (!FiniteMetrics(first) || first.width <= 0.0F || !SameMetrics(first, second)) {
    return false;
  }
  return metrics.CacheEntries() == entries && metrics.CacheBytes() == bytes;
}

// Exercise both cache bounds. Short unique runs hit the entry bound; 512-byte
// runs hit the byte bound before kMaxCacheEntries.
auto TestCacheBounds() -> bool {
  auto& metrics = lume::FontMetrics::Instance();
  if (!metrics.IsLoaded()) {
    return true;
  }
  constexpr std::size_t kMaxEntries = lume::FontMetrics::kMaxCacheEntries;
  constexpr std::size_t kMaxBytes = lume::FontMetrics::kMaxCacheBytes;

  // Entry bound.
  const std::size_t total = kMaxEntries + 44;
  for (std::size_t i = 0; i < total; ++i) {
    (void)metrics.Measure(std::to_string(i), 10.0F);
    if (metrics.CacheEntries() > kMaxEntries || metrics.CacheBytes() > kMaxBytes) {
      return false;
    }
  }
  const std::size_t entries_after = metrics.CacheEntries();
  const std::size_t bytes_after = metrics.CacheBytes();
  if (entries_after > kMaxEntries || bytes_after > kMaxBytes) {
    return false;
  }
  // The newest string is still cached; measuring it does not insert anything.
  if (entries_after == 0 || metrics.Measure(std::to_string(total - 1), 10.0F).width <= 0.0F ||
      metrics.CacheEntries() != entries_after || metrics.CacheBytes() != bytes_after) {
    return false;
  }
  // The oldest string was evicted and is inserted again on demand.
  (void)metrics.Measure("0", 10.0F);
  if (metrics.CacheEntries() == entries_after && metrics.CacheBytes() == bytes_after) {
    return false;
  }

  // Byte bound: 300 unique 512-byte runs exceed kMaxCacheBytes with fewer than
  // kMaxCacheEntries entries.
  constexpr std::size_t kRunBytes = 512;
  constexpr std::size_t kRuns = 300;
  for (std::size_t i = 0; i < kRuns; ++i) {
    (void)metrics.Measure(MakeRun(i, kRunBytes), 12.0F);
    if (metrics.CacheEntries() > kMaxEntries || metrics.CacheBytes() > kMaxBytes) {
      return false;
    }
  }
  if (metrics.CacheBytes() == 0 || metrics.CacheEntries() >= kMaxEntries) {
    return false;
  }
  const std::size_t large_entries = metrics.CacheEntries();
  const std::size_t large_bytes = metrics.CacheBytes();
  if (metrics.Measure(MakeRun(kRuns - 1, kRunBytes), 12.0F).width <= 0.0F ||
      metrics.CacheEntries() != large_entries || metrics.CacheBytes() != large_bytes) {
    return false;
  }
  (void)metrics.Measure(MakeRun(0, kRunBytes), 12.0F);
  return metrics.CacheEntries() != large_entries || metrics.CacheBytes() != large_bytes;
}

// Warm metric lookups must not allocate; this is the layout/paint steady state.
auto TestMeasureHitsDoNotAllocate() -> bool {
  auto& metrics = lume::FontMetrics::Instance();
  if (!metrics.IsLoaded() || !lume::bench::AllocationCounterAvailable()) {
    return true;
  }
  (void)metrics.Measure(kProbe, 18.0F);
  bool ok = true;
  lume::bench::SetAllocationCounting(true);
  lume::bench::ResetAllocations();
  for (int i = 0; i < 1000; ++i) {
    ok = ok && metrics.Measure(kProbe, 18.0F).width > 0.0F;
  }
  lume::bench::SetAllocationCounting(false);
  return ok && lume::bench::AllocationCount() == 0;
}

}  // namespace

auto main() -> int {
  const bool ok = TestInvalidPathKeepsDefault() && TestTwoAvailableFonts() && TestInvalidSizes() &&
                  TestHugeStringsNotCached() && TestCacheBounds() && TestMeasureHitsDoNotAllocate();
  if (!ok) {
    return 1;
  }
  std::println("test_text_font_cache: ok");
  return 0;
}
