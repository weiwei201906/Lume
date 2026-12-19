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
// runs bypass it: a huge string is shaped on demand but never retained. When a
// bound is exceeded, entries are evicted one at a time - first from the
// probationary generation, then from the protected generation - so only enough
// entries are dropped to fit the new one. A hit moves an entry into the
// protected generation; a key seen again shortly after being evicted is
// promoted straight to protected on its second miss. A rotating one-off label
// therefore churns through probation without displacing the hot set, and a
// cache full of hot entries can still make room for a new working set.
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <iterator>
#include <list>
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
  // The cache never holds more than this many blobs. Overflow evicts the
  // oldest probationary entries first, and only as many as needed.
  static constexpr std::size_t kMaxEntries = 256;

  // Upper bound on the retained key payload: the typeface key plus the text of
  // every entry. Fixed per-entry overhead is covered by kMaxEntries.
  static constexpr std::size_t kMaxBytes = 128 * 1024;

  // Runs longer than this are shaped but not cached. The bound keeps a single
  // huge string from evicting the whole hot set.
  static constexpr std::size_t kMaxTextBytes = 4096;

  TextBlobCache() = default;

  TextBlobCache(const TextBlobCache& other)
      : protected_(other.protected_),
        probation_(other.probation_),
        ghost_(other.ghost_),
        bytes_(other.bytes_) {
    RebuildIndex();
  }

  auto operator=(const TextBlobCache& other) -> TextBlobCache& {
    if (this != &other) {
      Clear();
      protected_ = other.protected_;
      probation_ = other.probation_;
      ghost_ = other.ghost_;
      bytes_ = other.bytes_;
      RebuildIndex();
    }
    return *this;
  }

  // Moving keeps the node-based lists and the index intact: the index holds
  // iterators into the lists, and std::list/std::unordered_map moves transfer
  // the nodes without invalidating them.
  TextBlobCache(TextBlobCache&& other) noexcept
      : protected_(std::move(other.protected_)),
        probation_(std::move(other.probation_)),
        index_(std::move(other.index_)),
        ghost_(std::move(other.ghost_)),
        bytes_(std::exchange(other.bytes_, 0)) {}

  auto operator=(TextBlobCache&& other) noexcept -> TextBlobCache& {
    if (this != &other) {
      protected_ = std::move(other.protected_);
      probation_ = std::move(other.probation_);
      index_ = std::move(other.index_);
      ghost_ = std::move(other.ghost_);
      bytes_ = std::exchange(other.bytes_, 0);
    }
    return *this;
  }

  // Drops every cached blob. Called when the typeface changes or the window
  // closes: both make previously shaped blobs invalid.
  void Clear() {
    index_.clear();
    protected_.clear();
    probation_.clear();
    ghost_.Clear();
    bytes_ = 0;
  }

  [[nodiscard]] auto size() const noexcept -> std::size_t {
    return protected_.size() + probation_.size();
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
    if (const auto cached = index_.find(KeyView{font_key, text, font_size});
        cached != index_.end()) {
      Touch(cached->second);
      return cached->second->blob;
    }
    std::shared_ptr<Blob> blob = factory(text, font_size);
    if (blob == nullptr) {
      return nullptr;
    }
    const std::size_t hash = HashKey(font_key, text, font_size);
    const bool seen = ghost_.Contains(hash);
    ghost_.Remove(hash);
    Entry entry{Key{std::string{font_key}, std::string{text}, font_size}, blob, seen};
    if (seen) {
      protected_.push_front(std::move(entry));
      (void)index_.emplace(protected_.front().key, protected_.begin());
    } else {
      probation_.push_front(std::move(entry));
      (void)index_.emplace(probation_.front().key, probation_.begin());
    }
    bytes_ += entry_bytes;
    EvictToLimits();
    // The local handle stays valid even when the new entry was the victim of
    // its own insertion (a first-sight label in a full, hot cache).
    return blob;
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

  struct Entry {
    Key key;
    std::shared_ptr<Blob> blob;
    bool is_protected = false;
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

  using Index = std::unordered_map<Key, typename std::list<Entry>::iterator, KeyHash, KeyEqual>;

  // Hashes of recently evicted keys, oldest first. Only hashes are kept, so a
  // collision can at worst promote a key early; it can never return a wrong
  // blob. The history is small and bounded and is touched only on a miss or an
  // eviction, never on a hit.
  class GhostHistory {
   public:
    static constexpr std::size_t kMaxEntries = 256;

    void Clear() noexcept {
      order_.clear();
      index_.clear();
      next_serial_ = 1;
    }

    [[nodiscard]] auto Contains(std::size_t hash) const noexcept -> bool {
      return index_.find(hash) != index_.end();
    }

    void Remove(std::size_t hash) noexcept {
      (void)index_.erase(hash);
    }

    void Add(std::size_t hash) {
      if (Contains(hash)) {
        return;
      }
      const std::uint64_t serial = next_serial_++;
      (void)index_.emplace(hash, serial);
      order_.emplace_back(hash, serial);
      while (order_.size() > kMaxEntries) {
        const auto oldest = order_.front();
        order_.pop_front();
        const auto found = index_.find(oldest.first);
        if (found != index_.end() && found->second == oldest.second) {
          (void)index_.erase(found);
        }
      }
    }

   private:
    std::deque<std::pair<std::size_t, std::uint64_t>> order_;
    std::unordered_map<std::size_t, std::uint64_t> index_;
    std::uint64_t next_serial_ = 1;
  };

  // Moves a hit to the front of the protected generation. A hit in probation
  // promotes the entry; splicing keeps the index iterator and key data valid.
  void Touch(typename std::list<Entry>::iterator entry) {
    if (entry->is_protected) {
      if (entry != protected_.begin()) {
        protected_.splice(protected_.begin(), protected_, entry);
      }
      return;
    }
    entry->is_protected = true;
    protected_.splice(protected_.begin(), probation_, entry);
  }

  // Drops one entry: the least recently used probationary entry when there is
  // one, otherwise the least recently used protected entry.
  void EvictOne() {
    auto& from = probation_.empty() ? protected_ : probation_;
    const auto victim = std::prev(from.end());
    ghost_.Add(HashKey(victim->key.font_key, victim->key.text, victim->key.font_size));
    (void)index_.erase(victim->key);
    bytes_ -= victim->key.font_key.size() + victim->key.text.size();
    from.erase(victim);
  }

  void EvictToLimits() {
    while (index_.size() > kMaxEntries || bytes_ > kMaxBytes) {
      EvictOne();
    }
  }

  void RebuildIndex() {
    index_.clear();
    index_.reserve(protected_.size() + probation_.size());
    for (auto entry = protected_.begin(); entry != protected_.end(); ++entry) {
      (void)index_.emplace(entry->key, entry);
    }
    for (auto entry = probation_.begin(); entry != probation_.end(); ++entry) {
      (void)index_.emplace(entry->key, entry);
    }
  }

  std::list<Entry> protected_;
  std::list<Entry> probation_;
  Index index_;
  GhostHistory ghost_;
  std::size_t bytes_ = 0;
};

}  // namespace lume
