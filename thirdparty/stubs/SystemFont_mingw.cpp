// MinGW stub for tgfx's SystemFont.cpp.
//
// tgfx's SystemFont.cpp uses a DirectWrite 3 overload that MinGW's dwrite_3.h
// does not declare. Lume does not use system font lookup; the two entry points
// return nullptr so the library links.
#include <memory>
#include <string>

#include "core/vectors/freetype/SystemFont.h"

namespace tgfx {

std::shared_ptr<Typeface> SystemFont::MakeFromName(const std::string& font_family,
                                                   const std::string& font_style) {
  (void)font_family;
  (void)font_style;
  return nullptr;
}

std::shared_ptr<Typeface> SystemFont::MakeFromName(const std::string& font_family,
                                                   FontStyle font_style) {
  (void)font_family;
  (void)font_style;
  return nullptr;
}

}  // namespace tgfx
