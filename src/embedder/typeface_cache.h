// Per-path typeface cache for the embedder.
//
// Loading a typeface from disk is expensive, so the embedder keeps one entry per
// requested path, including failed paths (a missing or broken font is not
// retried on every text command). The default typeface is separate from the
// per-path entries: resolving an explicit path never changes it, and a failed
// explicit path falls back to the default. The resolved key identifies the
// typeface that will actually be drawn, so shaped text blobs keyed by it share
// entries with the default face when a custom path falls back.
//
// The cache is tgfx-free so its positive/negative caching, fallback, and
// resolved-key behavior can be unit tested with a fake typeface.
#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace lume {

template <typename Typeface>
class TypefaceCache {
 public:
  using Loader = std::function<std::shared_ptr<Typeface>(const std::string& path)>;

  // A resolved typeface and the stable key that identifies it. `key` is valid
  // until the next SetDefault() or Clear(); the embedder uses it immediately to
  // look up a shaped text blob.
  struct Resolved {
    std::shared_ptr<Typeface> typeface;
    std::string_view key;
  };

  explicit TypefaceCache(Loader loader) : loader_(std::move(loader)) {}

  // Selects the default typeface. Tries `path` first when non-empty, then each
  // fallback in order. Returns false and keeps the previous default untouched
  // when nothing loads. Failed paths are remembered, so repeated attempts do
  // not hit the filesystem again.
  auto SetDefault(std::string_view path, std::span<const std::string_view> fallbacks) -> bool;

  // Resolves `requested_path`; empty asks for the default. A non-empty path is
  // loaded once and cached, including failures. A failed custom path falls
  // back to the default, or to a null typeface when no default exists. The
  // default is never changed by an explicit resolution.
  auto Resolve(std::string_view requested_path) -> Resolved;

  // Drops the default and every cached path entry (called when the window
  // closes). Counters are diagnostics and are not reset.
  void Clear();

  // Diagnostics for tests: successful loads and total loader attempts.
  [[nodiscard]] auto LoadCount() const noexcept -> std::size_t {
    return loads_;
  }

  [[nodiscard]] auto LoadAttempts() const noexcept -> std::size_t {
    return attempts_;
  }

  // Number of cached path entries, successes and failures alike. A default
  // loaded from a path is also stored here.
  [[nodiscard]] auto size() const noexcept -> std::size_t {
    return entries_.size();
  }

 private:
  struct Entry {
    std::shared_ptr<Typeface> typeface;
    bool failed = false;
  };

  struct StringHash {
    // Required spelling for standard-library heterogeneous lookup.
    // NOLINTNEXTLINE(readability-identifier-naming)
    using is_transparent = void;

    auto operator()(std::string_view value) const noexcept -> std::size_t {
      return std::hash<std::string_view>{}(value);
    }
  };

  struct StringEqual {
    // Required spelling for standard-library heterogeneous lookup.
    // NOLINTNEXTLINE(readability-identifier-naming)
    using is_transparent = void;

    auto operator()(std::string_view left, std::string_view right) const noexcept -> bool {
      return left == right;
    }
  };

  // Returns the entry for `path` and the map key that owns it, loading on a
  // miss. Hits never construct a std::string.
  auto FindOrLoad(std::string_view path) -> std::pair<Entry*, std::string_view>;
  void SetDefaultEntry(std::string_view key, std::shared_ptr<Typeface> typeface);

  Loader loader_;
  std::unordered_map<std::string, Entry, StringHash, StringEqual> entries_;
  std::shared_ptr<Typeface> default_typeface_;
  std::string default_key_;
  std::size_t loads_ = 0;
  std::size_t attempts_ = 0;
};

template <typename Typeface>
auto TypefaceCache<Typeface>::FindOrLoad(std::string_view path)
    -> std::pair<Entry*, std::string_view> {
  if (auto cached = entries_.find(path); cached != entries_.end()) {
    return {&cached->second, cached->first};
  }
  std::string key{path};
  ++attempts_;
  std::shared_ptr<Typeface> loaded = loader_ ? loader_(key) : nullptr;
  if (loaded == nullptr) {
    auto [inserted, added] = entries_.emplace(std::move(key), Entry{nullptr, true});
    (void)added;
    return {&inserted->second, inserted->first};
  }
  ++loads_;
  auto [inserted, added] = entries_.emplace(std::move(key), Entry{std::move(loaded), false});
  (void)added;
  return {&inserted->second, inserted->first};
}

template <typename Typeface>
void TypefaceCache<Typeface>::SetDefaultEntry(std::string_view key,
                                              std::shared_ptr<Typeface> typeface) {
  default_key_.assign(key);
  default_typeface_ = std::move(typeface);
}

template <typename Typeface>
auto TypefaceCache<Typeface>::SetDefault(std::string_view path,
                                         std::span<const std::string_view> fallbacks) -> bool {
  if (path.empty()) {
    if (default_typeface_ != nullptr) {
      return true;
    }
    for (const std::string_view candidate : fallbacks) {
      if (candidate.empty()) {
        continue;
      }
      auto [entry, key] = FindOrLoad(candidate);
      if (entry != nullptr && !entry->failed && entry->typeface != nullptr) {
        SetDefaultEntry(key, entry->typeface);
        return true;
      }
    }
    return false;
  }
  if (default_typeface_ != nullptr && default_key_ == path) {
    return true;
  }
  {
    auto [entry, key] = FindOrLoad(path);
    if (entry != nullptr && !entry->failed && entry->typeface != nullptr) {
      SetDefaultEntry(key, entry->typeface);
      return true;
    }
  }
  for (const std::string_view candidate : fallbacks) {
    if (candidate.empty() || candidate == path) {
      continue;
    }
    auto [entry, key] = FindOrLoad(candidate);
    if (entry != nullptr && !entry->failed && entry->typeface != nullptr) {
      SetDefaultEntry(key, entry->typeface);
      return true;
    }
  }
  return false;
}

template <typename Typeface>
auto TypefaceCache<Typeface>::Resolve(std::string_view requested_path) -> Resolved {
  if (requested_path.empty()) {
    return Resolved{default_typeface_, default_key_};
  }
  if (default_typeface_ != nullptr && requested_path == default_key_) {
    return Resolved{default_typeface_, default_key_};
  }
  auto [entry, key] = FindOrLoad(requested_path);
  if (entry == nullptr || entry->failed || entry->typeface == nullptr) {
    return Resolved{default_typeface_, default_key_};
  }
  return Resolved{entry->typeface, key};
}

template <typename Typeface>
void TypefaceCache<Typeface>::Clear() {
  default_typeface_.reset();
  default_key_.clear();
  entries_.clear();
}

}  // namespace lume
