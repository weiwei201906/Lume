module;

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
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

auto DecodeUtf8(std::string_view text, std::size_t* index) -> std::uint32_t {
  if (*index >= text.size()) {
    return 0xFFFD;
  }
  const auto lead = static_cast<std::uint8_t>(text[*index]);
  ++(*index);
  if (lead < 0x80) {
    return lead;
  }
  std::uint32_t code_point = 0;
  int continuation = 0;
  if ((lead & 0xE0) == 0xC0) {
    code_point = lead & 0x1F;
    continuation = 1;
  } else if ((lead & 0xF0) == 0xE0) {
    code_point = lead & 0x0F;
    continuation = 2;
  } else if ((lead & 0xF8) == 0xF0) {
    code_point = lead & 0x07;
    continuation = 3;
  } else {
    return 0xFFFD;
  }
  for (int i = 0; i < continuation; ++i) {
    if (*index >= text.size()) {
      return 0xFFFD;
    }
    const auto byte = static_cast<std::uint8_t>(text[*index]);
    if ((byte & 0xC0) != 0x80) {
      return 0xFFFD;
    }
    code_point = (code_point << 6) | (byte & 0x3F);
    ++(*index);
  }
  return code_point;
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

// FreeType rounds the requested font size down to whole pixels, so the
// measurement is a function of the pixel size alone. Keying the cache on that
// value lets a lookup share one entry for all fractional sizes that round to
// it. The face id keeps metrics for different font paths apart.
struct MeasureKey {
  std::string text;
  std::uint32_t pixel_size = 0;
  std::uint32_t face_id = 0;
};

struct MeasureKeyView {
  std::string_view text;
  std::uint32_t pixel_size = 0;
  std::uint32_t face_id = 0;
};

auto HashMeasureKey(std::string_view text, std::uint32_t pixel_size, std::uint32_t face_id) noexcept
    -> std::size_t {
  std::size_t hash = std::hash<std::string_view>{}(text);
  hash ^= std::hash<std::uint32_t>{}(pixel_size) + 0x9E3779B9U + (hash << 6U) + (hash >> 2U);
  hash ^= std::hash<std::uint32_t>{}(face_id) + 0x9E3779B9U + (hash << 6U) + (hash >> 2U);
  return hash;
}

struct MeasureKeyHash {
  // Required spelling for standard-library heterogeneous lookup.
  // NOLINTNEXTLINE(readability-identifier-naming)
  using is_transparent = void;

  auto operator()(const MeasureKey& key) const noexcept -> std::size_t {
    return HashMeasureKey(key.text, key.pixel_size, key.face_id);
  }

  auto operator()(MeasureKeyView key) const noexcept -> std::size_t {
    return HashMeasureKey(key.text, key.pixel_size, key.face_id);
  }
};

struct MeasureKeyEqual {
  // Required spelling for standard-library heterogeneous lookup.
  // NOLINTNEXTLINE(readability-identifier-naming)
  using is_transparent = void;

  auto operator()(const MeasureKey& left, const MeasureKey& right) const noexcept -> bool {
    return left.face_id == right.face_id && left.pixel_size == right.pixel_size &&
           left.text == right.text;
  }

  auto operator()(const MeasureKey& left, MeasureKeyView right) const noexcept -> bool {
    return left.face_id == right.face_id && left.pixel_size == right.pixel_size &&
           left.text == right.text;
  }

  auto operator()(MeasureKeyView left, const MeasureKey& right) const noexcept -> bool {
    return left.face_id == right.face_id && left.pixel_size == right.pixel_size &&
           left.text == right.text;
  }
};

using MeasureCache = std::unordered_map<MeasureKey, TextMetrics, MeasureKeyHash, MeasureKeyEqual>;

}  // namespace

struct FontMetrics::Impl {
  struct FaceEntry {
    FT_Face face = nullptr;
    std::uint32_t face_id = 0;
    bool failed = false;
  };

  FT_Library library = nullptr;
  // Every path ever resolved, including failures (negative cache).
  std::unordered_map<std::string, FaceEntry, StringHash, StringEqual> faces;
  // Points into `faces`; unordered_map references stay valid across rehash.
  FaceEntry* default_entry = nullptr;
  std::string default_path;
  std::uint32_t next_face_id = 1;
  std::size_t face_loads = 0;
  std::size_t face_load_attempts = 0;
  MeasureCache cache;
  std::size_t cache_bytes = 0;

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

  auto MeasureWithFace(FaceEntry& face, std::string_view text, float font_size) -> TextMetrics {
    // The caller validated font_size to [1, 4096], so this conversion is safe.
    const auto pixel_size = static_cast<std::uint32_t>(font_size);
    const bool cacheable = text.size() <= kMaxTextBytes;
    if (cacheable) {
      if (const auto cached = cache.find(MeasureKeyView{text, pixel_size, face.face_id});
          cached != cache.end()) {
        return cached->second;
      }
    }

    if (FT_Set_Pixel_Sizes(face.face, 0, static_cast<FT_UInt>(pixel_size)) != 0) {
      return FallbackMetrics(text, font_size);
    }

    float width = 0.0F;
    FT_UInt previous_glyph = 0;
    std::size_t index = 0;
    while (index < text.size()) {
      const std::uint32_t code_point = DecodeUtf8(text, &index);
      const FT_UInt glyph = FT_Get_Char_Index(face.face, code_point);
      if (previous_glyph != 0 && glyph != 0 && FT_HAS_KERNING(face.face)) {
        FT_Vector kerning{};
        if (FT_Get_Kerning(face.face, previous_glyph, glyph, FT_KERNING_DEFAULT, &kerning) == 0) {
          width += static_cast<float>(kerning.x) / 64.0F;
        }
      }
      if (FT_Load_Glyph(face.face, glyph, FT_LOAD_DEFAULT) == 0) {
        width += static_cast<float>(face.face->glyph->advance.x) / 64.0F;
      }
      previous_glyph = glyph;
    }

    const float height = static_cast<float>(face.face->size->metrics.height) / 64.0F;
    const float ascent = static_cast<float>(face.face->size->metrics.ascender) / 64.0F;
    const TextMetrics metrics{width, height, ascent};
    if (cacheable) {
      if (cache.size() >= kMaxCacheEntries || cache_bytes + text.size() > kMaxCacheBytes) {
        cache.clear();
        cache_bytes = 0;
      }
      auto [inserted, added] =
          cache.emplace(MeasureKey{std::string{text}, pixel_size, face.face_id}, metrics);
      (void)added;
      cache_bytes += text.size();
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
  return impl_ == nullptr ? 0 : impl_->cache.size();
}

auto FontMetrics::CacheBytes() const noexcept -> std::size_t {
  return impl_ == nullptr ? 0 : impl_->cache_bytes;
}

}  // namespace lume
