// The embedder's TextBlobCache is tgfx-free so its keying, bounds, clear, and
// allocation behavior can be tested without a window or a GPU device.
#include <cstddef>
#include <cstdio>
#include <limits>
#include <memory>
#include <string>
#include <string_view>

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

  cache.Clear();
  if (cache.size() != 0 || cache.bytes() != 0) {
    return false;
  }
  const auto rebuilt = cache.GetOrCreate("font", 12.0F, "hello", factory);
  return rebuilt != nullptr && rebuilt != first && factory.calls == 4 && cache.bytes() == 4 + 5;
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

// The cache is bounded by entries: after more distinct runs than kMaxEntries it
// clears wholesale and only the most recent entries remain.
auto TestEntryBound() -> bool {
  lume::TextBlobCache<Blob> cache;
  CountingFactory factory;
  const std::size_t total = lume::TextBlobCache<Blob>::kMaxEntries + 44;
  for (std::size_t i = 0; i < total; ++i) {
    (void)cache.GetOrCreate("font", 12.0F, "run" + std::to_string(i), factory);
    if (cache.size() > lume::TextBlobCache<Blob>::kMaxEntries ||
        cache.bytes() > lume::TextBlobCache<Blob>::kMaxBytes) {
      return false;
    }
  }
  if (factory.calls != total || cache.size() > lume::TextBlobCache<Blob>::kMaxEntries) {
    return false;
  }

  // The newest entry survived the clear; the oldest was evicted.
  const std::size_t before = factory.calls;
  (void)cache.GetOrCreate("font", 12.0F, "run" + std::to_string(total - 1), factory);
  if (factory.calls != before) {
    return false;
  }
  (void)cache.GetOrCreate("font", 12.0F, "run0", factory);
  return factory.calls == before + 1;
}

// The cache is also bounded by retained key bytes: with 512-byte runs the byte
// ceiling is reached well before kMaxEntries.
auto TestByteBound() -> bool {
  lume::TextBlobCache<Blob> cache;
  CountingFactory factory;
  constexpr std::size_t kRunBytes = 512;
  constexpr std::size_t kRuns = 300;
  for (std::size_t i = 0; i < kRuns; ++i) {
    (void)cache.GetOrCreate("font", 12.0F, MakeRun(i, kRunBytes), factory);
    if (cache.bytes() > lume::TextBlobCache<Blob>::kMaxBytes ||
        cache.size() > lume::TextBlobCache<Blob>::kMaxEntries) {
      return false;
    }
  }
  if (factory.calls != kRuns || cache.size() >= lume::TextBlobCache<Blob>::kMaxEntries ||
      cache.bytes() == 0) {
    return false;
  }
  // The newest run is still cached; the oldest was evicted by the byte bound.
  const std::size_t before = factory.calls;
  (void)cache.GetOrCreate("font", 12.0F, MakeRun(kRuns - 1, kRunBytes), factory);
  if (factory.calls != before) {
    return false;
  }
  (void)cache.GetOrCreate("font", 12.0F, MakeRun(0, kRunBytes), factory);
  return factory.calls == before + 1;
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
                  TestInvalidFontSizeBypassesCache() && TestEntryBound() && TestByteBound() &&
                  TestHugeStringsBypassCache() && TestHitsDoNotAllocate();
  if (!ok) {
    return 1;
  }

  std::puts("test_text_blob_cache: ok");
  return 0;
}
