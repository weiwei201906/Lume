// The embedder's TextBlobCache is tgfx-free so its keying, bounding, and clear
// behavior can be tested without a window or a GPU device.
#include <cstddef>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>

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

  // Font size and text are both part of the key.
  const auto other_size = cache.GetOrCreate("font", 13.0F, "hello", factory);
  const auto other_text = cache.GetOrCreate("font", 12.0F, "world", factory);
  if (other_size == first || other_text == first || factory.calls != 3 || cache.size() != 3) {
    return false;
  }

  cache.Clear();
  if (cache.size() != 0) {
    return false;
  }
  const auto rebuilt = cache.GetOrCreate("font", 12.0F, "hello", factory);
  return rebuilt != nullptr && rebuilt != first && factory.calls == 4;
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
  return cache.size() == 0 && calls == 2;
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
  return cache.size() == 0 && calls == 2;
}

// The cache is bounded: after more distinct runs than kMaxEntries it clears
// wholesale and only the most recent entries remain.
auto TestEntryBound() -> bool {
  lume::TextBlobCache<Blob> cache;
  CountingFactory factory;
  const std::size_t total = lume::TextBlobCache<Blob>::kMaxEntries + 44;
  for (std::size_t i = 0; i < total; ++i) {
    (void)cache.GetOrCreate("font", 12.0F, "run" + std::to_string(i), factory);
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

}  // namespace

auto main() -> int {
  if (!TestHitMissAndClear() || !TestNullResultIsNotCached() ||
      !TestInvalidFontSizeBypassesCache() || !TestEntryBound()) {
    return 1;
  }

  std::puts("test_text_blob_cache: ok");
  return 0;
}
