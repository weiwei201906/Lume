// Bounded cache from (font path, font pixel size, UTF-8 text) to a text blob.
//
// The embedder uses it to avoid re-shaping the same text run every frame. It is
// deliberately independent of tgfx so the cache can be unit-tested without a
// GPU device: the blob type is a template parameter and the caller supplies a
// factory for misses. When the cache reaches its entry bound it is cleared
// wholesale, matching the text metrics cache in lume.text.
#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace lume {

template <typename Blob>
class TextBlobCache {
 public:
  // The cache never holds more than this many blobs. Clearing on overflow
  // keeps the bookkeeping on the frame path to a single size check.
  static constexpr std::size_t kMaxEntries = 256;

  // Drops every cached blob. Called when the typeface changes or the window
  // closes: both make previously shaped blobs invalid.
  void Clear() {
    entries_.clear();
  }

  [[nodiscard]] auto size() const noexcept -> std::size_t {
    return entries_.size();
  }

  // Returns the cached blob for (font_path, font_size, text), or
  // factory(text, font_size) on a miss. A null factory result is not cached.
  // Non-positive and NaN font sizes bypass the cache because they cannot form
  // a stable key.
  template <typename Factory>
  auto GetOrCreate(std::string_view font_path, float font_size, std::string_view text,
                   Factory&& factory) -> std::shared_ptr<Blob> {
    if (!(font_size > 0.0F)) {
      return factory(text, font_size);
    }
    if (const auto cached = entries_.find(KeyView{font_path, text, font_size});
        cached != entries_.end()) {
      return cached->second;
    }
    std::shared_ptr<Blob> blob = factory(text, font_size);
    if (blob == nullptr) {
      return nullptr;
    }
    if (entries_.size() >= kMaxEntries) {
      entries_.clear();
    }
    return entries_
        .emplace(Key{std::string{font_path}, std::string{text}, font_size}, std::move(blob))
        .first->second;
  }

 private:
  struct Key {
    std::string font_path;
    std::string text;
    float font_size = 0.0F;
  };

  struct KeyView {
    std::string_view font_path;
    std::string_view text;
    float font_size = 0.0F;
  };

  static auto HashKey(std::string_view font_path, std::string_view text, float font_size) noexcept
      -> std::size_t {
    const std::size_t path_hash = std::hash<std::string_view>{}(font_path);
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
      return HashKey(key.font_path, key.text, key.font_size);
    }

    auto operator()(KeyView key) const noexcept -> std::size_t {
      return HashKey(key.font_path, key.text, key.font_size);
    }
  };

  struct KeyEqual {
    // Required spelling for standard-library heterogeneous lookup.
    // NOLINTNEXTLINE(readability-identifier-naming)
    using is_transparent = void;

    auto operator()(const Key& left, const Key& right) const noexcept -> bool {
      return left.font_size == right.font_size && left.font_path == right.font_path &&
             left.text == right.text;
    }

    auto operator()(const Key& left, KeyView right) const noexcept -> bool {
      return left.font_size == right.font_size && left.font_path == right.font_path &&
             left.text == right.text;
    }

    auto operator()(KeyView left, const Key& right) const noexcept -> bool {
      return left.font_size == right.font_size && left.font_path == right.font_path &&
             left.text == right.text;
    }
  };

  std::unordered_map<Key, std::shared_ptr<Blob>, KeyHash, KeyEqual> entries_;
};

}  // namespace lume
