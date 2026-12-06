module;

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>

#include <ft2build.h>

#include FT_FREETYPE_H

module lume.text;

import lume.config;

namespace lume {
namespace {

constexpr std::size_t kMaxCacheEntries = 4096;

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

// FreeType rounds the requested font size down to whole pixels, so the
// measurement is a function of the pixel size alone. Keying the cache on that
// value lets a lookup share one entry for all fractional sizes that round to
// it, and avoids building a key string on every call.
struct MeasureKey {
  std::string text;
  std::uint32_t pixel_size = 0;
};

struct MeasureKeyView {
  std::string_view text;
  std::uint32_t pixel_size = 0;
};

auto HashMeasureKey(std::string_view text, std::uint32_t pixel_size) noexcept -> std::size_t {
  const std::size_t text_hash = std::hash<std::string_view>{}(text);
  const std::size_t size_hash = std::hash<std::uint32_t>{}(pixel_size);
  return text_hash ^ (size_hash + 0x9E3779B9U + (text_hash << 6U) + (text_hash >> 2U));
}

struct MeasureKeyHash {
  // Required spelling for standard-library heterogeneous lookup.
  // NOLINTNEXTLINE(readability-identifier-naming)
  using is_transparent = void;

  auto operator()(const MeasureKey& key) const noexcept -> std::size_t {
    return HashMeasureKey(key.text, key.pixel_size);
  }

  auto operator()(MeasureKeyView key) const noexcept -> std::size_t {
    return HashMeasureKey(key.text, key.pixel_size);
  }
};

struct MeasureKeyEqual {
  // Required spelling for standard-library heterogeneous lookup.
  // NOLINTNEXTLINE(readability-identifier-naming)
  using is_transparent = void;

  auto operator()(const MeasureKey& left, const MeasureKey& right) const noexcept -> bool {
    return left.pixel_size == right.pixel_size && left.text == right.text;
  }

  auto operator()(const MeasureKey& left, MeasureKeyView right) const noexcept -> bool {
    return left.pixel_size == right.pixel_size && left.text == right.text;
  }

  auto operator()(MeasureKeyView left, const MeasureKey& right) const noexcept -> bool {
    return left.pixel_size == right.pixel_size && left.text == right.text;
  }
};

using MeasureCache = std::unordered_map<MeasureKey, TextMetrics, MeasureKeyHash, MeasureKeyEqual>;

}  // namespace

struct FontMetrics::Impl {
  FT_Library library = nullptr;
  FT_Face face = nullptr;
  std::string loaded_path;
  bool loaded_default = false;
  MeasureCache cache;

  ~Impl() {
    if (face != nullptr) {
      FT_Done_Face(face);
      face = nullptr;
    }
    if (library != nullptr) {
      FT_Done_FreeType(library);
      library = nullptr;
    }
  }

  auto LoadPath(const std::string& path) -> bool {
    if (face != nullptr && loaded_path == path) {
      return true;
    }
    if (library == nullptr && FT_Init_FreeType(&library) != 0) {
      return false;
    }
    if (face != nullptr) {
      FT_Done_Face(face);
      face = nullptr;
    }
    if (FT_New_Face(library, path.c_str(), 0, &face) != 0) {
      face = nullptr;
      loaded_path.clear();
      return false;
    }
    loaded_path = path;
    loaded_default = false;
    cache.clear();
    return true;
  }
};

FontMetrics::FontMetrics() : impl_(std::make_unique<Impl>()) {}

FontMetrics::~FontMetrics() = default;

auto FontMetrics::Instance() -> FontMetrics& {
  static FontMetrics instance;
  return instance;
}

auto FontMetrics::Load(std::string_view path) -> bool {
  if (!path.empty()) {
    return impl_->LoadPath(std::string{path});
  }
  if (impl_->face != nullptr && impl_->loaded_default) {
    return true;
  }
  const bool loaded = std::ranges::any_of(
      kDefaultFontCandidates,
      [this](std::string_view candidate) { return impl_->LoadPath(std::string{candidate}); });
  if (loaded) {
    impl_->loaded_default = true;
  }
  return loaded;
}

auto FontMetrics::IsLoaded() const noexcept -> bool {
  return impl_ != nullptr && impl_->face != nullptr;
}

auto FontMetrics::Measure(std::string_view text, float font_size) -> TextMetrics {
  if (!IsLoaded() || font_size <= 0.0F) {
    return FallbackMetrics(text, font_size);
  }

  const auto pixel_size = static_cast<std::uint32_t>(std::max(1.0F, font_size));
  if (const auto cached = impl_->cache.find(MeasureKeyView{text, pixel_size});
      cached != impl_->cache.end()) {
    return cached->second;
  }

  if (FT_Set_Pixel_Sizes(impl_->face, 0, static_cast<FT_UInt>(pixel_size)) != 0) {
    return FallbackMetrics(text, font_size);
  }

  float width = 0.0F;
  FT_UInt previous_glyph = 0;
  std::size_t index = 0;
  while (index < text.size()) {
    const std::uint32_t code_point = DecodeUtf8(text, &index);
    const FT_UInt glyph = FT_Get_Char_Index(impl_->face, code_point);
    if (previous_glyph != 0 && glyph != 0 && FT_HAS_KERNING(impl_->face)) {
      FT_Vector kerning{};
      if (FT_Get_Kerning(impl_->face, previous_glyph, glyph, FT_KERNING_DEFAULT, &kerning) == 0) {
        width += static_cast<float>(kerning.x) / 64.0F;
      }
    }
    if (FT_Load_Glyph(impl_->face, glyph, FT_LOAD_DEFAULT) == 0) {
      width += static_cast<float>(impl_->face->glyph->advance.x) / 64.0F;
    }
    previous_glyph = glyph;
  }

  const float height = static_cast<float>(impl_->face->size->metrics.height) / 64.0F;
  const float ascent = static_cast<float>(impl_->face->size->metrics.ascender) / 64.0F;
  const TextMetrics metrics{width, height, ascent};
  if (impl_->cache.size() >= kMaxCacheEntries) {
    impl_->cache.clear();
  }
  impl_->cache.emplace(MeasureKey{std::string{text}, pixel_size}, metrics);
  return metrics;
}

}  // namespace lume
