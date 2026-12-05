module;

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include <ft2build.h>

#include FT_FREETYPE_H

module lume.text;

namespace lume {
namespace {

auto FallbackMetrics(std::string_view text, float font_size) -> TextMetrics {
  constexpr float kAverageGlyphWidth = 0.56F;
  constexpr float kLineHeight = 1.35F;
  return TextMetrics{static_cast<float>(text.size()) * font_size * kAverageGlyphWidth,
                     font_size * kLineHeight, font_size};
}

auto DecodeUtf8(std::string_view text, std::size_t* index) -> std::uint32_t {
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

}  // namespace

struct FontMetrics::Impl {
  FT_Library library = nullptr;
  FT_Face face = nullptr;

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
    if (library == nullptr && FT_Init_FreeType(&library) != 0) {
      return false;
    }
    if (face != nullptr) {
      FT_Done_Face(face);
      face = nullptr;
    }
    if (FT_New_Face(library, path.c_str(), 0, &face) != 0) {
      face = nullptr;
      return false;
    }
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
  const char* candidates[] = {
      "C:/Windows/Fonts/segoeui.ttf",
      "C:/Windows/Fonts/arial.ttf",
      "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
      "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
      "/System/Library/Fonts/Helvetica.ttc",
  };
  for (const char* candidate : candidates) {
    if (impl_->LoadPath(candidate)) {
      return true;
    }
  }
  return false;
}

auto FontMetrics::IsLoaded() const noexcept -> bool {
  return impl_ != nullptr && impl_->face != nullptr;
}

auto FontMetrics::Measure(std::string_view text, float font_size) -> TextMetrics {
  if (!IsLoaded() || font_size <= 0.0F) {
    return FallbackMetrics(text, font_size);
  }

  const auto pixel_size = static_cast<FT_UInt>(std::max(1.0F, font_size));
  if (FT_Set_Pixel_Sizes(impl_->face, 0, pixel_size) != 0) {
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
  return TextMetrics{width, height, ascent};
}

}  // namespace lume
