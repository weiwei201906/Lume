// The embedder's TextBlobCache is tgfx-free so its keying, bounds, eviction,
// clear, and allocation behavior can be tested without a window or a GPU
// device.
#include <cstddef>
#include <cstdio>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bench_alloc.h"
#include "embedder/text_blob_cache.h"

namespace {

using Blob = std::string;

struct CountingFactory {
  std::size_t calls = 0;

  auto operator()(std::string_view text, float font_size) -> std::shared_ptr<Blob> {
    (void)font_size;
    ++calls;
    return std::make_shared<Blob>(text);
  }
};

auto MakeRun(std::size_t index, std::size_t size) -> std::string {
  std::string run = std::to_string(index) + ":";
  run.resize(size, 'x');
  return run;
}

auto TestHitMissAndClear() -> bool {
  lume::TextBlobCache<Blob> cache;
  CountingFactory factory;

  const auto first = cache.GetOrCreate("font", 12.0F, "hello", factory);
  const auto second = cache.GetOrCreate("font", 12.0F, "hello", factory);
  if (first == nullptr || second == nullptr || first != second || *first != "hello") {
    return false;
  }
  if (factory.calls != 1 || cache.size() != 1) {
    return false;
  }
  if (cache.bytes() != 4 + 5) {
    return false;
  }

  // Font size and text are both part of the key.
  const auto other_size = cache.GetOrCreate("font", 13.0F, "hello", factory);
  const auto other_text = cache.GetOrCreate("font", 12.0F, "world", factory);
  if (other_size == first || other_text == first || factory.calls != 3 || cache.size() != 3) {
    return false;
  }

  // The blob key keeps the exact float size: a fractional size is a distinct
  // entry rather than truncating to the 12 px blob.
  const auto fractional_size = cache.GetOrCreate("font", 12.5F, "hello", factory);
  const auto fractional_hit = cache.GetOrCreate("font", 12.5F, "hello", factory);
  if (fractional_size == first || fractional_hit != fractional_size || factory.calls != 4 ||
      cache.size() != 4) {
    return false;
  }

  cache.Clear();
  if (cache.size() != 0 || cache.bytes() != 0) {
    return false;
  }
  const auto rebuilt = cache.GetOrCreate("font", 12.0F, "hello", factory);
  return rebuilt != nullptr && rebuilt != first && factory.calls == 5 && cache.bytes() == 4 + 5;
}

auto TestNullResultIsNotCached() -> bool {
  lume::TextBlobCache<Blob> cache;
  std::size_t calls = 0;
  const auto factory = [&calls](std::string_view text, float font_size) -> std::shared_ptr<Blob> {
    (void)text;
    (void)font_size;
    ++calls;
    return nullptr;
  };
  if (cache.GetOrCreate("font", 12.0F, "empty", factory) != nullptr) {
    return false;
  }
  if (cache.GetOrCreate("font", 12.0F, "empty", factory) != nullptr) {
    return false;
  }
  return cache.size() == 0 && cache.bytes() == 0 && calls == 2;
}

auto TestInvalidFontSizeBypassesCache() -> bool {
  lume::TextBlobCache<Blob> cache;
  std::size_t calls = 0;
  const auto factory = [&calls](std::string_view text, float font_size) -> std::shared_ptr<Blob> {
    (void)font_size;
    ++calls;
    return std::make_shared<Blob>(text);
  };
  (void)cache.GetOrCreate("font", 0.0F, "zero", factory);
  (void)cache.GetOrCreate("font", -1.0F, "negative", factory);
  (void)cache.GetOrCreate("font", 0.5F, "fractional", factory);
  (void)cache.GetOrCreate("font", 4097.0F, "over", factory);
  (void)cache.GetOrCreate("font", std::numeric_limits<float>::quiet_NaN(), "nan", factory);
  (void)cache.GetOrCreate("font", std::numeric_limits<float>::infinity(), "inf", factory);
  (void)cache.GetOrCreate("font", 1.0e20F, "huge", factory);
  return cache.size() == 0 && cache.bytes() == 0 && calls == 7;
}

// The cache is bounded by entries: overflow evicts the oldest runs one at a
// time, retaining the newest kMaxEntries runs instead of clearing wholesale.
auto TestEntryBound() -> bool {
  lume::TextBlobCache<Blob> cache;
  CountingFactory factory;
  constexpr std::size_t kMaxEntries = lume::TextBlobCache<Blob>::kMaxEntries;
  const std::size_t total = kMaxEntries + 44;
  for (std::size_t i = 0; i < total; ++i) {
    (void)cache.GetOrCreate("font", 12.0F, "run" + std::to_string(i), factory);
    if (cache.size() > kMaxEntries || cache.bytes() > lume::TextBlobCache<Blob>::kMaxBytes) {
      return false;
    }
  }
  if (factory.calls != total || cache.size() != kMaxEntries) {
    return false;
  }

  // The newest kMaxEntries runs are still cached; the oldest 44 were evicted.
  const std::size_t before = factory.calls;
  for (std::size_t i = total - kMaxEntries; i < total; ++i) {
    (void)cache.GetOrCreate("font", 12.0F, "run" + std::to_string(i), factory);
  }
  if (factory.calls != before) {
    return false;
  }
  for (std::size_t i = 0; i < total - kMaxEntries; ++i) {
    const std::size_t misses = factory.calls;
    (void)cache.GetOrCreate("font", 12.0F, "run" + std::to_string(i), factory);
    if (factory.calls != misses + 1 || cache.size() != kMaxEntries ||
        cache.bytes() > lume::TextBlobCache<Blob>::kMaxBytes) {
      return false;
    }
  }
  return true;
}

// A hit promotes an entry out of probation. Entry overflow then drops the
// oldest probationary entries only: one new label evicts exactly one old one,
// and the promoted hot entries survive.
auto TestIncrementalEntryEviction() -> bool {
  lume::TextBlobCache<Blob> cache;
  CountingFactory factory;
  constexpr std::size_t kMaxEntries = lume::TextBlobCache<Blob>::kMaxEntries;
  for (std::size_t i = 0; i < kMaxEntries; ++i) {
    (void)cache.GetOrCreate("font", 12.0F, "label" + std::to_string(i), factory);
  }
  if (cache.size() != kMaxEntries || factory.calls != kMaxEntries) {
    return false;
  }
  // Touch the two oldest labels so recency protects them from the next evictions.
  (void)cache.GetOrCreate("font", 12.0F, "label0", factory);
  (void)cache.GetOrCreate("font", 12.0F, "label1", factory);
  if (factory.calls != kMaxEntries) {
    return false;
  }
  for (std::size_t i = 0; i < 4; ++i) {
    (void)cache.GetOrCreate("font", 12.0F, "extra" + std::to_string(i), factory);
    if (factory.calls != kMaxEntries + i + 1 || cache.size() != kMaxEntries ||
        cache.bytes() > lume::TextBlobCache<Blob>::kMaxBytes) {
      return false;
    }
  }
  const std::size_t calls = factory.calls;
  // Hot labels 0 and 1 and the surviving labels 6..255 (plus the new extras)
  // are hits; labels 2..5 were the four victims.
  (void)cache.GetOrCreate("font", 12.0F, "label0", factory);
  (void)cache.GetOrCreate("font", 12.0F, "label1", factory);
  (void)cache.GetOrCreate("font", 12.0F, "label6", factory);
  (void)cache.GetOrCreate("font", 12.0F, "label" + std::to_string(kMaxEntries - 1), factory);
  (void)cache.GetOrCreate("font", 12.0F, "extra3", factory);
  if (factory.calls != calls) {
    return false;
  }
  for (std::size_t i = 2; i < 6; ++i) {
    const std::size_t misses = factory.calls;
    (void)cache.GetOrCreate("font", 12.0F, "label" + std::to_string(i), factory);
    if (factory.calls != misses + 1 || cache.size() != kMaxEntries ||
        cache.bytes() > lume::TextBlobCache<Blob>::kMaxBytes) {
      return false;
    }
  }
  return true;
}

// The cache is also bounded by retained key bytes: with 512-byte runs the byte
// ceiling is reached well before kMaxEntries, and each new run evicts only the
// oldest runs needed to fit it.
auto TestByteBound() -> bool {
  lume::TextBlobCache<Blob> cache;
  CountingFactory factory;
  constexpr std::size_t kRunBytes = 512;
  constexpr std::size_t kRuns = 300;
  constexpr std::size_t kEntryBytes = 4 + kRunBytes;  // "font" key plus text
  constexpr std::size_t kRetained = lume::TextBlobCache<Blob>::kMaxBytes / kEntryBytes;
  for (std::size_t i = 0; i < kRuns; ++i) {
    (void)cache.GetOrCreate("font", 12.0F, MakeRun(i, kRunBytes), factory);
    if (cache.bytes() > lume::TextBlobCache<Blob>::kMaxBytes ||
        cache.size() > lume::TextBlobCache<Blob>::kMaxEntries) {
      return false;
    }
  }
  if (factory.calls != kRuns || cache.size() != kRetained ||
      cache.bytes() != kRetained * kEntryBytes ||
      cache.size() >= lume::TextBlobCache<Blob>::kMaxEntries) {
    return false;
  }
  // Every retained run hits; the runs before them were evicted in order.
  const std::size_t before = factory.calls;
  for (std::size_t i = kRuns - kRetained; i < kRuns; ++i) {
    (void)cache.GetOrCreate("font", 12.0F, MakeRun(i, kRunBytes), factory);
  }
  if (factory.calls != before) {
    return false;
  }
  for (std::size_t i = 0; i < kRuns - kRetained; ++i) {
    const std::size_t misses = factory.calls;
    (void)cache.GetOrCreate("font", 12.0F, MakeRun(i, kRunBytes), factory);
    if (factory.calls != misses + 1 || cache.size() != kRetained ||
        cache.bytes() > lume::TextBlobCache<Blob>::kMaxBytes) {
      return false;
    }
  }
  return true;
}

// Byte-limit overflow evicts only enough entries to fit the new one. Filling
// 127 entries of 1024 key bytes and then inserting a 4096-byte entry drops
// exactly the three oldest entries, keeps a promoted hot entry, and lands on
// the byte limit.
auto TestByteLimitEvictsEnough() -> bool {
  lume::TextBlobCache<Blob> cache;
  CountingFactory factory;
  constexpr std::size_t kEntryBytes = 1024;
  constexpr std::size_t kRunBytes = kEntryBytes - 4;  // font_key "font"
  constexpr std::size_t kBigBytes = 4096;
  constexpr std::size_t kBigTextBytes = kBigBytes - 4;
  constexpr std::size_t kFilled = 127;
  constexpr std::size_t kExpectedBytes = lume::TextBlobCache<Blob>::kMaxBytes;
  constexpr std::size_t kExpectedEntries = kFilled - 3 + 1;
  for (std::size_t i = 0; i < kFilled; ++i) {
    (void)cache.GetOrCreate("font", 12.0F, MakeRun(i, kRunBytes), factory);
    if (cache.size() > lume::TextBlobCache<Blob>::kMaxEntries || cache.bytes() > kExpectedBytes) {
      return false;
    }
  }
  if (cache.size() != kFilled || cache.bytes() != kFilled * kEntryBytes) {
    return false;
  }
  // Promote entry 5 so it must survive the byte-pressure eviction.
  if (cache.GetOrCreate("font", 12.0F, MakeRun(5, kRunBytes), factory) == nullptr ||
      factory.calls != kFilled) {
    return false;
  }
  const std::size_t calls = factory.calls;
  const auto big = cache.GetOrCreate("font", 12.0F, MakeRun(1000, kBigTextBytes), factory);
  if (big == nullptr || factory.calls != calls + 1) {
    return false;
  }
  // 127 * 1024 + 4096 - 3 * 1024 == kMaxBytes: exactly three victims fit.
  if (cache.size() != kExpectedEntries || cache.bytes() != kExpectedBytes) {
    return false;
  }
  const std::size_t after = factory.calls;
  // The hot entry, the newest old runs, and the new blob are all still cached.
  (void)cache.GetOrCreate("font", 12.0F, MakeRun(5, kRunBytes), factory);
  (void)cache.GetOrCreate("font", 12.0F, MakeRun(3, kRunBytes), factory);
  (void)cache.GetOrCreate("font", 12.0F, MakeRun(4, kRunBytes), factory);
  (void)cache.GetOrCreate("font", 12.0F, MakeRun(6, kRunBytes), factory);
  (void)cache.GetOrCreate("font", 12.0F, MakeRun(kFilled - 1, kRunBytes), factory);
  (void)cache.GetOrCreate("font", 12.0F, MakeRun(1000, kBigTextBytes), factory);
  if (factory.calls != after || cache.size() != kExpectedEntries ||
      cache.bytes() != kExpectedBytes) {
    return false;
  }
  // The three oldest runs were the victims and are misses now; each miss cannot
  // be admitted because the cache is exactly at its byte limit.
  for (std::size_t i = 0; i < 3; ++i) {
    const std::size_t before = factory.calls;
    (void)cache.GetOrCreate("font", 12.0F, MakeRun(i, kRunBytes), factory);
    if (factory.calls != before + 1 || cache.size() != kExpectedEntries ||
        cache.bytes() != kExpectedBytes) {
      return false;
    }
  }
  return true;
}

// A hot set of kMaxEntries labels plus one rotating label per frame: after two
// warm-up frames every hot label is a hit and only the rotating label misses.
// A one-off rotating label must not displace the hot set even though the two
// together exceed the entry bound.
auto TestRotatingLabelKeepsHotSet() -> bool {
  lume::TextBlobCache<Blob> cache;
  CountingFactory factory;
  constexpr std::size_t kHot = lume::TextBlobCache<Blob>::kMaxEntries;
  constexpr std::size_t kWarmupFrames = 2;
  constexpr std::size_t kFrames = 300;
  std::vector<std::string> hot;
  hot.reserve(kHot);
  std::size_t hot_bytes = 0;
  for (std::size_t i = 0; i < kHot; ++i) {
    hot.emplace_back("hot-label-" + std::to_string(i));
    hot_bytes += 4 + hot.back().size();  // "font" key plus text
  }
  const auto rotating = [](std::size_t frame) { return "rotating-label-" + std::to_string(frame); };
  // Warm up with full frames, including rotating labels, so the hot set is
  // promoted out of probation while one-off labels churn through it.
  for (std::size_t frame = 0; frame < kWarmupFrames; ++frame) {
    for (const auto& label : hot) {
      (void)cache.GetOrCreate("font", 12.0F, label, factory);
    }
    (void)cache.GetOrCreate("font", 12.0F, rotating(frame), factory);
    if (cache.size() > kHot || cache.bytes() > lume::TextBlobCache<Blob>::kMaxBytes) {
      return false;
    }
  }
  if (cache.size() != kHot || cache.bytes() != hot_bytes) {
    return false;
  }

  std::size_t hot_hits = 0;
  std::size_t hot_misses = 0;
  std::size_t rotating_misses = 0;
  for (std::size_t frame = kWarmupFrames; frame < kWarmupFrames + kFrames; ++frame) {
    const std::size_t before_hot = factory.calls;
    for (const auto& label : hot) {
      if (cache.GetOrCreate("font", 12.0F, label, factory) == nullptr) {
        return false;
      }
    }
    const std::size_t hot_missed = factory.calls - before_hot;
    hot_misses += hot_missed;
    hot_hits += kHot - hot_missed;
    const std::size_t before_rotating = factory.calls;
    (void)cache.GetOrCreate("font", 12.0F, rotating(frame), factory);
    const std::size_t rotating_missed = factory.calls - before_rotating;
    rotating_misses += rotating_missed;
    // At most one miss per frame, and it is the rotating label.
    if (hot_missed != 0 || rotating_missed != 1) {
      return false;
    }
    if (cache.size() != kHot || cache.bytes() != hot_bytes ||
        cache.bytes() > lume::TextBlobCache<Blob>::kMaxBytes) {
      return false;
    }
  }
  const std::size_t total = hot_hits + hot_misses + rotating_misses;
  return hot_misses == 0 && rotating_misses == kFrames && hot_hits == kFrames * kHot &&
         hot_hits * 100 > total * 99;
}

// Runs up to kMaxTextBytes are cached; anything longer is shaped but not
// retained, so the hot set is never evicted by one huge string.
auto TestHugeStringsBypassCache() -> bool {
  lume::TextBlobCache<Blob> cache;
  CountingFactory factory;
  const std::string at_limit(lume::TextBlobCache<Blob>::kMaxTextBytes, 'a');
  const auto first = cache.GetOrCreate("font", 12.0F, at_limit, factory);
  const auto second = cache.GetOrCreate("font", 12.0F, at_limit, factory);
  if (first == nullptr || second != first || factory.calls != 1 || cache.size() != 1 ||
      cache.bytes() != 4 + at_limit.size()) {
    return false;
  }

  const std::string huge(lume::TextBlobCache<Blob>::kMaxTextBytes + 1, 'b');
  const std::size_t entries = cache.size();
  const std::size_t bytes = cache.bytes();
  const auto huge_first = cache.GetOrCreate("font", 12.0F, huge, factory);
  const auto huge_second = cache.GetOrCreate("font", 12.0F, huge, factory);
  if (huge_first == nullptr || huge_second == nullptr || factory.calls != 3) {
    return false;
  }
  return cache.size() == entries && cache.bytes() == bytes;
}

// A huge string bypasses a full cache without evicting any hot entry.
auto TestHugeStringDoesNotEvictHotSet() -> bool {
  lume::TextBlobCache<Blob> cache;
  CountingFactory factory;
  constexpr std::size_t kMaxEntries = lume::TextBlobCache<Blob>::kMaxEntries;
  for (std::size_t i = 0; i < kMaxEntries; ++i) {
    (void)cache.GetOrCreate("font", 12.0F, "hot" + std::to_string(i), factory);
  }
  const std::size_t entries = cache.size();
  const std::size_t bytes = cache.bytes();
  const std::size_t calls = factory.calls;
  const std::string huge(lume::TextBlobCache<Blob>::kMaxTextBytes + 1, 'z');
  (void)cache.GetOrCreate("font", 12.0F, huge, factory);
  (void)cache.GetOrCreate("font", 12.0F, huge, factory);
  if (factory.calls != calls + 2 || cache.size() != entries || cache.bytes() != bytes) {
    return false;
  }
  // The hot set is untouched.
  (void)cache.GetOrCreate("font", 12.0F, "hot0", factory);
  (void)cache.GetOrCreate("font", 12.0F, "hot" + std::to_string(kMaxEntries - 1), factory);
  return factory.calls == calls + 2 && cache.size() == entries && cache.bytes() == bytes;
}

// Copying and moving preserve the retained entries and the shared blobs, and a
// moved-from cache can be cleared and reused.
auto TestCopyAndMove() -> bool {
  lume::TextBlobCache<Blob> cache;
  CountingFactory factory;
  const auto first = cache.GetOrCreate("font", 12.0F, "hello", factory);
  (void)cache.GetOrCreate("font", 12.0F, "world", factory);
  if (first == nullptr || cache.size() != 2) {
    return false;
  }
  const std::size_t bytes = cache.bytes();
  const std::size_t calls = factory.calls;

  lume::TextBlobCache<Blob> copy{cache};
  if (copy.size() != 2 || copy.bytes() != bytes ||
      copy.GetOrCreate("font", 12.0F, "hello", factory) != first || factory.calls != calls) {
    return false;
  }

  lume::TextBlobCache<Blob> assigned;
  (void)assigned.GetOrCreate("font", 12.0F, "stale", factory);
  assigned = cache;
  const std::size_t after_assigned = factory.calls;
  if (assigned.size() != 2 || assigned.bytes() != bytes ||
      assigned.GetOrCreate("font", 12.0F, "world", factory) == nullptr ||
      factory.calls != after_assigned) {
    return false;
  }
  cache.Clear();
  if (copy.size() != 2 || assigned.size() != 2) {
    return false;
  }

  lume::TextBlobCache<Blob> moved{std::move(copy)};
  lume::TextBlobCache<Blob> moved_assigned;
  (void)moved_assigned.GetOrCreate("font", 12.0F, "stale", factory);
  const std::size_t after_stale = factory.calls;
  moved_assigned = std::move(assigned);
  return moved.size() == 2 && moved.bytes() == bytes && moved_assigned.size() == 2 &&
         moved_assigned.bytes() == bytes &&
         moved.GetOrCreate("font", 12.0F, "hello", factory) == first &&
         moved_assigned.GetOrCreate("font", 12.0F, "world", factory) != nullptr &&
         factory.calls == after_stale;
}

// Cache hits do not allocate: this is the per-text-command steady-state path.
auto TestHitsDoNotAllocate() -> bool {
  if (!lume::bench::AllocationCounterAvailable()) {
    return true;
  }
  lume::TextBlobCache<Blob> cache;
  CountingFactory factory;
  const std::string text = "warm path";
  const auto warm = cache.GetOrCreate("font", 12.0F, text, factory);
  if (warm == nullptr || factory.calls != 1) {
    return false;
  }

  bool ok = true;
  lume::bench::SetAllocationCounting(true);
  lume::bench::ResetAllocations();
  for (int i = 0; i < 1000; ++i) {
    const auto hit = cache.GetOrCreate("font", 12.0F, text, factory);
    ok = ok && hit == warm;
  }
  lume::bench::SetAllocationCounting(false);
  return ok && factory.calls == 1 && lume::bench::AllocationCount() == 0;
}

}  // namespace

auto main() -> int {
  const bool ok = TestHitMissAndClear() && TestNullResultIsNotCached() &&
                  TestInvalidFontSizeBypassesCache() && TestEntryBound() &&
                  TestIncrementalEntryEviction() && TestByteBound() &&
                  TestByteLimitEvictsEnough() && TestRotatingLabelKeepsHotSet() &&
                  TestHugeStringsBypassCache() && TestHugeStringDoesNotEvictHotSet() &&
                  TestCopyAndMove() && TestHitsDoNotAllocate();
  if (!ok) {
    return 1;
  }

  std::puts("test_text_blob_cache: ok");
  return 0;
}
