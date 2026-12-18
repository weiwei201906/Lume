// Bounded cache from (resolved typeface key, font pixel size, UTF-8 text) to a
// text blob.
//
// The embedder uses it to avoid re-shaping the same text run every frame. It is
// deliberately independent of tgfx so the cache can be unit-tested without a
// GPU device: the blob type is a template parameter and the caller supplies a
// factory for misses. The caller passes the resolved typeface key rather than
// the requested path, so a custom path that falls back to the default face
// shares blob entries with the default.
//
// The cache is bounded by entry count and by the retained key bytes, and long
// runs bypass it: a huge string is shaped on demand but never retained. Both
// bounds clear the cache wholesale on overflow, matching the text metrics cache
// in lume.text.
#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

#include "text/font_size.h"

namespace lume {

template <typename Blob>
class TextBlobCache {
 public:
  // The cache never holds more than this many blobs. Clearing on overflow
  // keeps the bookkeeping on the frame path to a single size check.
  static constexpr std::size_t kMaxEntries = 256;

  // Upper bound on the retained key payload: the typeface key plus the text of
  // every entry. Fixed per-entry overhead is covered by kMaxEntries.
  static constexpr std::size_t kMaxBytes = 128 * 1024;

  // Runs longer than this are shaped but not cached. The bound keeps a single
  // huge string from evicting the whole hot set.
  static constexpr std::size_t kMaxTextBytes = 4096;

  // Drops every cached blob. Called when the typeface changes or the window
  // closes: both make previously shaped blobs invalid.
  void Clear() {
    entries_.clear();
    bytes_ = 0;
  }

  [[nodiscard]] auto size() const noexcept -> std::size_t {
    return entries_.size();
  }

  // Retained key payload bytes across all entries; exposed for tests and
  // diagnostics.
  [[nodiscard]] auto bytes() const noexcept -> std::size_t {
    return bytes_;
  }

  // Returns the cached blob for (font_key, font_size, text), or
  // factory(text, font_size) on a miss. A null factory result, an invalid font
  // size, and a run too large to cache are not stored. Invalid sizes are
  // rejected before any float-to-integer conversion.
  template <typename Factory>
  auto GetOrCreate(std::string_view font_key, float font_size, std::string_view text,
                   Factory&& factory) -> std::shared_ptr<Blob> {
    if (!IsValidFontSize(font_size)) {
      return factory(text, font_size);
    }
    const std::size_t entry_bytes = font_key.size() + text.size();
    if (text.size() > kMaxTextBytes || entry_bytes > kMaxBytes) {
      return factory(text, font_size);
    }
    if (const auto cached = entries_.find(KeyView{font_key, text, font_size});
        cached != entries_.end()) {
      return cached->second;
    }
    std::shared_ptr<Blob> blob = factory(text, font_size);
    if (blob == nullptr) {
      return nullptr;
    }
    if (entries_.size() >= kMaxEntries || bytes_ + entry_bytes > kMaxBytes) {
      Clear();
    }
    auto [inserted, added] =
        entries_.emplace(Key{std::string{font_key}, std::string{text}, font_size}, std::move(blob));
    (void)added;
    bytes_ += entry_bytes;
    return inserted->second;
  }

 private:
  struct Key {
    std::string font_key;
    std::string text;
    float font_size = 0.0F;
  };

  struct KeyView {
    std::string_view font_key;
    std::string_view text;
    float font_size = 0.0F;
  };

  static auto HashKey(std::string_view font_key, std::string_view text, float font_size) noexcept
      -> std::size_t {
    const std::size_t path_hash = std::hash<std::string_view>{}(font_key);
    const std::size_t text_hash = std::hash<std::string_view>{}(text);
    const std::size_t size_hash = std::hash<float>{}(font_size);
    std::size_t result =
        text_hash ^ (size_hash + 0x9E3779B9U + (text_hash << 6U) + (text_hash >> 2U));
    return result ^ (path_hash + 0x9E3779B9U + (result << 6U) + (result >> 2U));
  }

  struct KeyHash {
    // Required spelling for standard-library heterogeneous lookup.
    // NOLINTNEXTLINE(readability-identifier-naming)
    using is_transparent = void;

    auto operator()(const Key& key) const noexcept -> std::size_t {
      return HashKey(key.font_key, key.text, key.font_size);
    }

    auto operator()(KeyView key) const noexcept -> std::size_t {
      return HashKey(key.font_key, key.text, key.font_size);
    }
  };

  struct KeyEqual {
    // Required spelling for standard-library heterogeneous lookup.
    // NOLINTNEXTLINE(readability-identifier-naming)
    using is_transparent = void;

    auto operator()(const Key& left, const Key& right) const noexcept -> bool {
      return left.font_size == right.font_size && left.font_key == right.font_key &&
             left.text == right.text;
    }

    auto operator()(const Key& left, KeyView right) const noexcept -> bool {
      return left.font_size == right.font_size && left.font_key == right.font_key &&
             left.text == right.text;
    }

    auto operator()(KeyView left, const Key& right) const noexcept -> bool {
      return left.font_size == right.font_size && left.font_key == right.font_key &&
             left.text == right.text;
    }
  };

  std::unordered_map<Key, std::shared_ptr<Blob>, KeyHash, KeyEqual> entries_;
  std::size_t bytes_ = 0;
};

}  // namespace lume
