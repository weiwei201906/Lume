// Font metrics robustness and caching: per-path faces, invalid path handling,
// explicit-path measurement, invalid size rejection, and bounded metric caches.
// Font-dependent checks run only when a platform font candidate exists.
#include <array>
#include <cmath>
#include <cstddef>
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

// The metrics cache keys on the full float font size. Fractional sizes that
// used to truncate to the same integer pixel size must be separate misses with
// their own ascent/height, and repeating either size must be a hit.
auto TestFractionalSizesAreDistinctKeys() -> bool {
  auto& metrics = lume::FontMetrics::Instance();
  if (!metrics.IsLoaded()) {
    return true;
  }
  constexpr std::string_view kRun = "Fractional size cache key probe";
  const std::size_t entries_before = metrics.CacheEntries();
  const std::size_t bytes_before = metrics.CacheBytes();
  const std::size_t misses_before = metrics.CacheMisses();
  const std::size_t hits_before = metrics.CacheHits();
  const lume::TextMetrics whole = metrics.Measure(kRun, 25.0F);
  const lume::TextMetrics fractional = metrics.Measure(kRun, 25.5F);
  if (!FiniteMetrics(whole) || !FiniteMetrics(fractional) ||
      metrics.CacheMisses() != misses_before + 2 || metrics.CacheHits() != hits_before ||
      metrics.CacheEntries() != entries_before + 2 ||
      metrics.CacheBytes() != bytes_before + (2 * kRun.size())) {
    return false;
  }
  if (!(fractional.ascent > whole.ascent) || !(fractional.height > whole.height)) {
    return false;
  }

  const std::size_t entries_after = metrics.CacheEntries();
  const std::size_t bytes_after = metrics.CacheBytes();
  const lume::TextMetrics fractional_again = metrics.Measure(kRun, 25.5F);
  const lume::TextMetrics whole_again = metrics.Measure(kRun, 25.0F);
  return SameMetrics(fractional_again, fractional) && SameMetrics(whole_again, whole) &&
         metrics.CacheHits() == hits_before + 2 && metrics.CacheMisses() == misses_before + 2 &&
         metrics.CacheEntries() == entries_after && metrics.CacheBytes() == bytes_after;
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
  const std::size_t hits = metrics.CacheHits();
  const std::size_t misses = metrics.CacheMisses();
  const lume::TextMetrics first = metrics.Measure(huge, 16.0F);
  const lume::TextMetrics second = metrics.Measure(huge, 16.0F);
  if (!FiniteMetrics(first) || first.width <= 0.0F || !SameMetrics(first, second)) {
    return false;
  }
  return metrics.CacheEntries() == entries && metrics.CacheBytes() == bytes &&
         metrics.CacheHits() == hits && metrics.CacheMisses() == misses;
}

// Exercise both cache bounds. Short unique runs hit the entry bound; 512-byte
// runs hit the byte bound before kMaxCacheEntries. Overflow evicts the oldest
// entries incrementally instead of clearing the cache: the newest entry stays
// cached and the oldest entry is a miss.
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
  if (entries_after != kMaxEntries || bytes_after > kMaxBytes) {
    return false;
  }
  // The newest string is still cached: measuring it is a hit that changes
  // neither the entries nor the retained bytes.
  {
    const std::size_t hits = metrics.CacheHits();
    const std::size_t misses = metrics.CacheMisses();
    if (metrics.Measure(std::to_string(total - 1), 10.0F).width <= 0.0F ||
        metrics.CacheHits() != hits + 1 || metrics.CacheMisses() != misses ||
        metrics.CacheEntries() != entries_after || metrics.CacheBytes() != bytes_after) {
      return false;
    }
  }
  // The oldest string was evicted: measuring it is a miss. The cache is full,
  // so the reinsertion evicts another entry instead of growing.
  {
    const std::size_t misses = metrics.CacheMisses();
    (void)metrics.Measure("0", 10.0F);
    if (metrics.CacheMisses() != misses + 1 || metrics.CacheEntries() != entries_after ||
        metrics.CacheEntries() > kMaxEntries || metrics.CacheBytes() > kMaxBytes) {
      return false;
    }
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
  // The newest large run is still cached: a hit with no cache growth.
  {
    const std::size_t hits = metrics.CacheHits();
    const std::size_t misses = metrics.CacheMisses();
    if (metrics.Measure(MakeRun(kRuns - 1, kRunBytes), 12.0F).width <= 0.0F ||
        metrics.CacheHits() != hits + 1 || metrics.CacheMisses() != misses ||
        metrics.CacheEntries() != large_entries || metrics.CacheBytes() != large_bytes) {
      return false;
    }
  }
  // The oldest large run was evicted: measuring it is a miss, and the
  // reinsertion evicts another entry instead of clearing or growing the cache.
  {
    const std::size_t misses = metrics.CacheMisses();
    (void)metrics.Measure(MakeRun(0, kRunBytes), 12.0F);
    if (metrics.CacheMisses() != misses + 1 || metrics.CacheEntries() > kMaxEntries ||
        metrics.CacheBytes() > kMaxBytes) {
      return false;
    }
  }
  // The newest large run survived the reinsertion and is still a hit.
  {
    const std::size_t hits = metrics.CacheHits();
    const std::size_t misses = metrics.CacheMisses();
    (void)metrics.Measure(MakeRun(kRuns - 1, kRunBytes), 12.0F);
    return metrics.CacheHits() == hits + 1 && metrics.CacheMisses() == misses;
  }
}

// Byte-limit overflow evicts as many entries as needed, not the whole cache:
// measuring a 4096-byte run into a nearly full cache drops several older runs
// and still retains the new run, under both bounds.
auto TestByteLimitMultiEviction() -> bool {
  auto& metrics = lume::FontMetrics::Instance();
  if (!metrics.IsLoaded()) {
    return true;
  }
  constexpr std::size_t kMaxEntries = lume::FontMetrics::kMaxCacheEntries;
  constexpr std::size_t kMaxBytes = lume::FontMetrics::kMaxCacheBytes;
  constexpr std::size_t kRunBytes = 512;
  // Top the cache up with unique 512-byte runs so the next one would overflow
  // the byte bound.
  std::size_t filler = 100000;
  while (metrics.CacheBytes() + kRunBytes <= kMaxBytes && filler < 100000 + kMaxEntries) {
    (void)metrics.Measure(MakeRun(filler, kRunBytes), 12.0F);
    ++filler;
    if (metrics.CacheEntries() > kMaxEntries || metrics.CacheBytes() > kMaxBytes) {
      return false;
    }
  }
  if (metrics.CacheBytes() + kRunBytes <= kMaxBytes) {
    return false;
  }
  const std::size_t entries_before = metrics.CacheEntries();
  const std::size_t bytes_before = metrics.CacheBytes();
  const std::size_t hits_before = metrics.CacheHits();
  const std::size_t misses_before = metrics.CacheMisses();
  const std::string big = MakeRun(100500, lume::FontMetrics::kMaxTextBytes);
  if (big.size() != lume::FontMetrics::kMaxTextBytes) {
    return false;
  }
  const lume::TextMetrics measured = metrics.Measure(big, 12.0F);
  if (!FiniteMetrics(measured) || measured.width <= 0.0F ||
      metrics.CacheMisses() != misses_before + 1 || metrics.CacheHits() != hits_before) {
    return false;
  }
  // The new run is 4096 bytes and the cache had less than 512 bytes of slack,
  // so at least eight 512-byte entries had to go; the cache did not clear and
  // did not grow past its bounds.
  const std::size_t entries_after = metrics.CacheEntries();
  const std::size_t bytes_after = metrics.CacheBytes();
  if (entries_after > kMaxEntries || bytes_after > kMaxBytes ||
      entries_after + 6 > entries_before || bytes_after >= bytes_before + big.size()) {
    return false;
  }
  // The new run is retained; measuring it again is a hit with no state change.
  const std::size_t hits_after = metrics.CacheHits();
  const std::size_t misses_after = metrics.CacheMisses();
  return metrics.Measure(big, 12.0F).width > 0.0F && metrics.CacheHits() == hits_after + 1 &&
         metrics.CacheMisses() == misses_after && metrics.CacheEntries() == entries_after &&
         metrics.CacheBytes() == bytes_after;
}

// A hot set that fills the metrics cache plus one rotating label per frame.
// After two warm-up frames every hot label is a hit, only the rotating label
// misses (one per frame), and the cache stays exactly at its entry and byte
// bounds. A one-off rotating label must not displace the hot set even though
// the two together exceed the entry bound.
auto TestRotatingHotSet() -> bool {
  auto& metrics = lume::FontMetrics::Instance();
  if (!metrics.IsLoaded() && !metrics.Load("")) {
    return true;
  }
  constexpr std::size_t kHot = lume::FontMetrics::kMaxCacheEntries;
  constexpr std::size_t kWarmupFrames = 2;
  constexpr std::size_t kFrames = 300;
  std::vector<std::string> hot;
  hot.reserve(kHot);
  std::size_t hot_bytes = 0;
  for (std::size_t i = 0; i < kHot; ++i) {
    hot.push_back("hot" + std::to_string(i));
    hot.back().resize(8, 'h');
    hot_bytes += hot.back().size();
  }
  const auto rotating = [](std::size_t frame) { return "rotating-" + std::to_string(frame); };
  // Warm up with full frames, including rotating labels. When the cache was
  // not empty, the first frame fills probation and the second promotes the
  // hot set through the ghost history while evicting the old entries.
  for (std::size_t frame = 0; frame < kWarmupFrames; ++frame) {
    for (const auto& label : hot) {
      (void)metrics.Measure(label, 10.0F);
    }
    (void)metrics.Measure(rotating(frame), 10.0F);
    if (metrics.CacheEntries() > kHot || metrics.CacheBytes() > lume::FontMetrics::kMaxCacheBytes) {
      return false;
    }
  }
  if (metrics.CacheEntries() != kHot || metrics.CacheBytes() != hot_bytes) {
    return false;
  }

  std::size_t hot_hits = 0;
  std::size_t hot_misses = 0;
  std::size_t rotating_misses = 0;
  for (std::size_t frame = kWarmupFrames; frame < kWarmupFrames + kFrames; ++frame) {
    const std::size_t hits_before = metrics.CacheHits();
    const std::size_t misses_before = metrics.CacheMisses();
    for (const auto& label : hot) {
      if (metrics.Measure(label, 10.0F).width <= 0.0F) {
        return false;
      }
    }
    const std::size_t hot_hit = metrics.CacheHits() - hits_before;
    const std::size_t hot_miss = metrics.CacheMisses() - misses_before;
    const std::size_t rotating_hits_before = metrics.CacheHits();
    const std::size_t rotating_misses_before = metrics.CacheMisses();
    (void)metrics.Measure(rotating(frame), 10.0F);
    const std::size_t rotating_hit = metrics.CacheHits() - rotating_hits_before;
    const std::size_t rotating_miss = metrics.CacheMisses() - rotating_misses_before;
    hot_hits += hot_hit;
    hot_misses += hot_miss;
    rotating_misses += rotating_miss;
    // At most one miss per frame, and it is the rotating label.
    if (hot_miss != 0 || hot_hit != kHot || rotating_hit != 0 || rotating_miss != 1) {
      return false;
    }
    if (metrics.CacheEntries() != kHot || metrics.CacheBytes() != hot_bytes ||
        metrics.CacheBytes() > lume::FontMetrics::kMaxCacheBytes) {
      return false;
    }
  }
  const std::size_t total = hot_hits + hot_misses + rotating_misses;
  return hot_misses == 0 && rotating_misses == kFrames && hot_hits == kFrames * kHot &&
         hot_hits * 100 > total * 99;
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
                  TestFractionalSizesAreDistinctKeys() && TestHugeStringsNotCached() &&
                  TestCacheBounds() && TestByteLimitMultiEviction() &&
                  TestMeasureHitsDoNotAllocate() && TestRotatingHotSet();
  if (!ok) {
    return 1;
  }
  std::println("test_text_font_cache: ok");
  return 0;
}
