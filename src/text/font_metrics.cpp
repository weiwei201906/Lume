module;

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <iterator>
#include <list>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

#include <ft2build.h>

#include FT_FREETYPE_H

#include "text/font_size.h"

module lume.text;

import lume.config;

namespace lume {
namespace {

constexpr std::size_t kMaxCacheEntries = FontMetrics::kMaxCacheEntries;
constexpr std::size_t kMaxCacheBytes = FontMetrics::kMaxCacheBytes;
constexpr std::size_t kMaxTextBytes = FontMetrics::kMaxTextBytes;

auto FallbackMetrics(std::string_view text, float font_size) -> TextMetrics {
  constexpr float kAsciiGlyphWidth = 0.56F;
  constexpr float kWideGlyphWidth = 1.0F;
  constexpr float kLineHeight = 1.35F;
  std::size_t ascii_count = 0;
  std::size_t wide_count = 0;
  for (const char character : text) {
    const auto byte = static_cast<unsigned char>(character);
    if ((byte & 0xC0) == 0x80) {
      continue;
    }
    if (byte < 0x80) {
      ++ascii_count;
    } else {
      ++wide_count;
    }
  }
  const float width = ((static_cast<float>(ascii_count) * kAsciiGlyphWidth) +
                       (static_cast<float>(wide_count) * kWideGlyphWidth)) *
                      font_size;
  return TextMetrics{width, font_size * kLineHeight, font_size};
}

// Decodes one UTF-8 sequence the way tgfx::UTF::NextUTF8 does: a valid
// sequence advances `index` by its length, while an invalid or truncated
// sequence consumes the rest of the text and returns -1. The embedder maps
// that -1 to one unmapped code point, so measurement must decode identically.
auto NextUtf8(std::string_view text, std::size_t* index) -> std::int32_t {
  const std::size_t start = *index;
  if (start >= text.size()) {
    *index = text.size();
    return -1;
  }
  const auto lead = static_cast<std::uint8_t>(text[start]);
  if (lead < 0x80U) {
    *index = start + 1;
    return static_cast<std::int32_t>(lead);
  }
  std::size_t length = 0;
  std::uint32_t code_point = 0;
  if (lead >= 0xC2U && lead <= 0xDFU) {
    length = 2;
    code_point = lead & 0x1FU;
  } else if (lead >= 0xE0U && lead <= 0xEFU) {
    length = 3;
    code_point = lead & 0x0FU;
  } else if (lead >= 0xF0U && lead <= 0xF4U) {
    length = 4;
    code_point = lead & 0x07U;
  } else {
    *index = text.size();
    return -1;
  }
  for (std::size_t offset = 1; offset < length; ++offset) {
    if (start + offset >= text.size()) {
      *index = text.size();
      return -1;
    }
    const auto byte = static_cast<std::uint8_t>(text[start + offset]);
    if ((byte & 0xC0U) != 0x80U) {
      *index = text.size();
      return -1;
    }
    code_point = (code_point << 6U) | (byte & 0x3FU);
  }
  *index = start + length;
  return static_cast<std::int32_t>(code_point);
}

// Line metrics mirror tgfx::FTScalerContext::onComputeFontMetrics: ratios
// come from the face's typographic ascender/descender/height and are scaled
// by the exact requested float size, so fractional sizes do not snap to whole
// pixels. TextMetrics uses positive ascent and line height, matching what Tgfx
// reserves above and below the baseline.
auto ComputeLineMetrics(FT_Face face, float font_size) -> TextMetrics {
  const auto upem = static_cast<float>(face->units_per_EM);
  if (FT_IS_SCALABLE(face) && upem > 0.0F) {
    const float ascent = static_cast<float>(face->ascender) / upem;
    const float descent = -static_cast<float>(face->descender) / upem;
    const float leading =
        std::max(0.0F, (static_cast<float>(face->height) + static_cast<float>(face->descender) -
                        static_cast<float>(face->ascender)) /
                           upem);
    return TextMetrics{0.0F, (ascent + descent + leading) * font_size, ascent * font_size};
  }
  // Bitmap-only faces have no outline units. Tgfx scales the selected strike
  // metrics to the requested size; mirror that so the baseline agrees there
  // too.
  const auto y_ppem = static_cast<float>(face->size->metrics.y_ppem);
  if (y_ppem > 0.0F) {
    const float scale = font_size / y_ppem;
    const float ascent = static_cast<float>(face->size->metrics.ascender) / 64.0F * scale;
    const float descent = -static_cast<float>(face->size->metrics.descender) / 64.0F * scale;
    const float leading = std::max(
        0.0F, static_cast<float>(face->size->metrics.height) / 64.0F * scale - ascent - descent);
    return TextMetrics{0.0F, ascent + descent + leading, ascent};
  }
  return TextMetrics{0.0F, static_cast<float>(face->size->metrics.height) / 64.0F,
                     static_cast<float>(face->size->metrics.ascender) / 64.0F};
}

// Faces are keyed by the path that was requested. The key lookup is
// heterogeneous, so a cache hit does not construct a std::string.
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

// Advances are shaped at the requested float size (Tgfx scales and hints
// glyphs at that exact size), so the cache key keeps every bit of the font
// size. Valid sizes are finite and at least 1.0, so -0.0 and NaN cannot occur
// and equality matches bit equality. The face id keeps metrics for different
// font paths apart.
struct MeasureKey {
  std::string text;
  float font_size = 0.0F;
  std::uint32_t face_id = 0;
};

struct MeasureKeyView {
  std::string_view text;
  float font_size = 0.0F;
  std::uint32_t face_id = 0;
};

auto HashMeasureKey(std::string_view text, float font_size, std::uint32_t face_id) noexcept
    -> std::size_t {
  std::size_t hash = std::hash<std::string_view>{}(text);
  const auto size_bits = std::bit_cast<std::uint32_t>(font_size);
  hash ^= std::hash<std::uint32_t>{}(size_bits) + 0x9E3779B9U + (hash << 6U) + (hash >> 2U);
  hash ^= std::hash<std::uint32_t>{}(face_id) + 0x9E3779B9U + (hash << 6U) + (hash >> 2U);
  return hash;
}

// The index keys are views into the owning text of the list entries, so a
// lookup allocates nothing and the key is stored once.
struct MeasureKeyViewHash {
  auto operator()(MeasureKeyView key) const noexcept -> std::size_t {
    return HashMeasureKey(key.text, key.font_size, key.face_id);
  }
};

struct MeasureKeyViewEqual {
  auto operator()(MeasureKeyView left, MeasureKeyView right) const noexcept -> bool {
    return left.face_id == right.face_id && left.font_size == right.font_size &&
           left.text == right.text;
  }
};

// Hashes of recently evicted metric keys, oldest first. Only hashes are kept:
// a collision can at worst promote a key early, never return wrong metrics.
// The history is small and bounded and is touched only on a miss or an
// eviction, never on a hit.
class GhostHistory {
 public:
  static constexpr std::size_t kMaxEntries = 256;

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

}  // namespace

struct FontMetrics::Impl {
  struct FaceEntry {
    FT_Face face = nullptr;
    std::uint32_t face_id = 0;
    bool failed = false;
  };

  struct MeasureEntry {
    MeasureKey key;
    TextMetrics metrics;
    bool is_protected = false;
  };

  using MeasureIndex = std::unordered_map<MeasureKeyView, std::list<MeasureEntry>::iterator,
                                          MeasureKeyViewHash, MeasureKeyViewEqual>;

  FT_Library library = nullptr;
  // Every path ever resolved, including failures (negative cache).
  std::unordered_map<std::string, FaceEntry, StringHash, StringEqual> faces;
  // Points into `faces`; unordered_map references stay valid across rehash.
  FaceEntry* default_entry = nullptr;
  std::string default_path;
  std::uint32_t next_face_id = 1;
  std::size_t face_loads = 0;
  std::size_t face_load_attempts = 0;
  // Two generations: new keys enter probation, and a hit or a key seen again
  // right after eviction (the ghost history) moves it into protected. Eviction
  // takes the least recently used probationary entry first, so a rotating
  // one-off label does not disturb the hot set; protected entries are only
  // dropped once probation is empty.
  std::list<MeasureEntry> protected_entries;
  std::list<MeasureEntry> probation_entries;
  MeasureIndex measure_index;
  GhostHistory ghost;
  std::size_t cache_bytes = 0;
  std::size_t cache_hits = 0;
  std::size_t cache_misses = 0;
  std::uint64_t generation = 0;

  ~Impl() {
    for (auto& pair : faces) {
      if (pair.second.face != nullptr) {
        FT_Done_Face(pair.second.face);
        pair.second.face = nullptr;
      }
    }
    if (library != nullptr) {
      FT_Done_FreeType(library);
      library = nullptr;
    }
  }

  auto EnsureLibrary() -> bool {
    if (library != nullptr) {
      return true;
    }
    if (FT_Init_FreeType(&library) != 0) {
      library = nullptr;
      return false;
    }
    return true;
  }

  // Returns the entry for `path`, loading it on a miss. A failed load is
  // remembered as a failed entry so later commands do not retry the file.
  auto FindOrLoadFace(std::string_view path) -> FaceEntry* {
    if (auto cached = faces.find(path); cached != faces.end()) {
      return &cached->second;
    }
    if (!EnsureLibrary()) {
      return nullptr;
    }
    std::string key{path};
    ++face_load_attempts;
    FT_Face face = nullptr;
    if (FT_New_Face(library, key.c_str(), 0, &face) != 0 || face == nullptr) {
      if (face != nullptr) {
        FT_Done_Face(face);
      }
      auto [inserted, added] = faces.emplace(std::move(key), FaceEntry{nullptr, 0, true});
      (void)added;
      return &inserted->second;
    }
    ++face_loads;
    auto [inserted, added] = faces.emplace(std::move(key), FaceEntry{face, next_face_id++, false});
    (void)added;
    return &inserted->second;
  }

  // Explicit paths never change the default. A failed explicit path falls back
  // to the default face; a null default means fallback metrics.
  auto ResolveFace(std::string_view explicit_path) -> FaceEntry* {
    if (explicit_path.empty()) {
      return default_entry;
    }
    if (default_entry != nullptr && explicit_path == default_path) {
      return default_entry;
    }
    FaceEntry* entry = FindOrLoadFace(explicit_path);
    if (entry == nullptr || entry->failed || entry->face == nullptr) {
      return default_entry;
    }
    return entry;
  }

  // Moves a hit to the front of the protected generation. Splicing keeps the
  // index iterator and the key views valid.
  auto TouchMeasure(std::list<MeasureEntry>::iterator entry) -> void {
    if (entry->is_protected) {
      if (entry != protected_entries.begin()) {
        protected_entries.splice(protected_entries.begin(), protected_entries, entry);
      }
      return;
    }
    entry->is_protected = true;
    protected_entries.splice(protected_entries.begin(), probation_entries, entry);
  }

  // Drops one entry: the least recently used probationary entry when there is
  // one, otherwise the least recently used protected entry.
  auto EvictOneMeasure() -> void {
    auto& from = probation_entries.empty() ? protected_entries : probation_entries;
    const auto victim = std::prev(from.end());
    ghost.Add(HashMeasureKey(victim->key.text, victim->key.font_size, victim->key.face_id));
    (void)measure_index.erase(
        MeasureKeyView{victim->key.text, victim->key.font_size, victim->key.face_id});
    cache_bytes -= victim->key.text.size();
    from.erase(victim);
  }

  auto EvictMeasuresToLimits() -> void {
    while (measure_index.size() > kMaxCacheEntries || cache_bytes > kMaxCacheBytes) {
      EvictOneMeasure();
    }
  }

  auto MeasureWithFace(FaceEntry& face, std::string_view text, float font_size) -> TextMetrics {
    const bool cacheable = text.size() <= kMaxTextBytes;
    if (cacheable) {
      const auto cached = measure_index.find(MeasureKeyView{text, font_size, face.face_id});
      if (cached != measure_index.end()) {
        const auto entry = cached->second;
        TouchMeasure(entry);
        ++cache_hits;
        return entry->metrics;
      }
      ++cache_misses;
    }

    // Mirror the FreeType size request Tgfx's FTScalerContext makes: the float
    // size is truncated to 26.6 fixed point at 72 DPI, so the hinted advances
    // the renderer uses come out identically.
    const auto char_size = static_cast<FT_F26Dot6>(font_size * 64.0F);
    if (FT_Set_Char_Size(face.face, char_size, char_size, 72, 72) != 0) {
      return FallbackMetrics(text, font_size);
    }

    // Tgfx's TextBlob::MakeFrom positions each glyph by the advance of its
    // code point and applies no kerning or ligature substitution in this
    // revision. Layout therefore sums the same advances with the same load
    // flags instead of adding FreeType kerning, which the renderer never
    // applies.
    FT_Int32 load_flags = FT_LOAD_NO_BITMAP | FT_LOAD_IGNORE_GLOBAL_ADVANCE_WIDTH |
                          FT_LOAD_TARGET_NORMAL | FT_LOAD_BITMAP_METRICS_ONLY;
    if (FT_HAS_COLOR(face.face)) {
      load_flags |= FT_LOAD_COLOR;
    }

    float width = 0.0F;
    std::size_t index = 0;
    while (index < text.size()) {
      const std::int32_t code_point = NextUtf8(text, &index);
      if (code_point < 0) {
        // One invalid tail becomes one unmapped code point in the renderer.
        width += font_size * 0.5F;
        break;
      }
      const FT_UInt glyph = FT_Get_Char_Index(face.face, static_cast<FT_ULong>(code_point));
      if (glyph == 0) {
        // The renderer reserves half the font size for an unmapped code point
        // instead of loading .notdef.
        width += font_size * 0.5F;
        continue;
      }
      if (FT_Load_Glyph(face.face, glyph, load_flags) == 0) {
        width += static_cast<float>(face.face->glyph->advance.x) / 64.0F;
      }
    }

    TextMetrics metrics = ComputeLineMetrics(face.face, font_size);
    metrics.width = width;
    if (cacheable) {
      const std::size_t hash = HashMeasureKey(text, font_size, face.face_id);
      const bool seen = ghost.Contains(hash);
      ghost.Remove(hash);
      auto& target = seen ? protected_entries : probation_entries;
      target.push_front(
          MeasureEntry{MeasureKey{std::string{text}, font_size, face.face_id}, metrics, seen});
      (void)measure_index.emplace(MeasureKeyView{target.front().key.text, font_size, face.face_id},
                                  target.begin());
      cache_bytes += text.size();
      EvictMeasuresToLimits();
    }
    return metrics;
  }
};

FontMetrics::FontMetrics() : impl_(std::make_unique<Impl>()) {}

FontMetrics::~FontMetrics() = default;

auto FontMetrics::Instance() -> FontMetrics& {
  static FontMetrics instance;
  return instance;
}

auto FontMetrics::Load(std::string_view path) -> bool {
  if (path.empty()) {
    // Loading the platform default never replaces an already selected default.
    if (impl_->default_entry != nullptr) {
      return true;
    }
    for (const std::string_view candidate : kDefaultFontCandidates) {
      Impl::FaceEntry* entry = impl_->FindOrLoadFace(candidate);
      if (entry != nullptr && !entry->failed && entry->face != nullptr) {
        impl_->default_entry = entry;
        impl_->default_path.assign(candidate);
        ++impl_->generation;
        return true;
      }
    }
    return false;
  }
  if (impl_->default_entry != nullptr && impl_->default_path == path) {
    return true;
  }
  Impl::FaceEntry* entry = impl_->FindOrLoadFace(path);
  if (entry == nullptr || entry->failed || entry->face == nullptr) {
    // An invalid path never destroys the current default face.
    return false;
  }
  impl_->default_entry = entry;
  impl_->default_path.assign(path);
  ++impl_->generation;
  return true;
}

auto FontMetrics::IsLoaded() const noexcept -> bool {
  return impl_ != nullptr && impl_->default_entry != nullptr &&
         impl_->default_entry->face != nullptr;
}

auto FontMetrics::Measure(std::string_view text, float font_size) -> TextMetrics {
  if (!IsValidFontSize(font_size)) {
    return FallbackMetrics(text, FallbackFontSize(font_size));
  }
  Impl::FaceEntry* face = impl_->default_entry;
  if (face == nullptr || face->face == nullptr) {
    return FallbackMetrics(text, font_size);
  }
  return impl_->MeasureWithFace(*face, text, font_size);
}

auto FontMetrics::Measure(std::string_view text, float font_size, std::string_view font_path)
    -> TextMetrics {
  if (!IsValidFontSize(font_size)) {
    return FallbackMetrics(text, FallbackFontSize(font_size));
  }
  Impl::FaceEntry* face = impl_->ResolveFace(font_path);
  if (face == nullptr || face->face == nullptr) {
    return FallbackMetrics(text, font_size);
  }
  return impl_->MeasureWithFace(*face, text, font_size);
}

auto FontMetrics::FaceLoadCount() const noexcept -> std::size_t {
  return impl_ == nullptr ? 0 : impl_->face_loads;
}

auto FontMetrics::FaceLoadAttempts() const noexcept -> std::size_t {
  return impl_ == nullptr ? 0 : impl_->face_load_attempts;
}

auto FontMetrics::CacheEntries() const noexcept -> std::size_t {
  return impl_ == nullptr ? 0 : impl_->measure_index.size();
}

auto FontMetrics::CacheBytes() const noexcept -> std::size_t {
  return impl_ == nullptr ? 0 : impl_->cache_bytes;
}

auto FontMetrics::CacheHits() const noexcept -> std::size_t {
  return impl_ == nullptr ? 0 : impl_->cache_hits;
}

auto FontMetrics::CacheMisses() const noexcept -> std::size_t {
  return impl_ == nullptr ? 0 : impl_->cache_misses;
}

auto FontMetrics::Generation() const noexcept -> std::uint64_t {
  return impl_ == nullptr ? 0 : impl_->generation;
}

}  // namespace lume
