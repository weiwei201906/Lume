// CPU text measurement must agree with the embedder's Tgfx text model. Tgfx
// shapes each code point into one glyph and positions glyphs by their advances
// (no kerning or ligature substitution in this revision), reserves half the
// font size for an unmapped code point, and scales metrics by the requested
// float size. These checks pin those properties without a renderer.
import std;
import lume;

namespace {

// U+10FFFF is a noncharacter and U+0378 is unassigned, so no platform font
// maps either of them.
constexpr std::string_view kUnmapped = "\xF4\x8F\xBF\xBF";
constexpr std::string_view kAnotherUnmapped = "\xCD\xB8";

auto Finite(const lume::TextMetrics& metrics) -> bool {
  return std::isfinite(metrics.width) && std::isfinite(metrics.height) &&
         std::isfinite(metrics.ascent) && metrics.width >= 0.0F && metrics.height >= 0.0F &&
         metrics.ascent >= 0.0F;
}

auto TestBasicMetrics() -> bool {
  auto& metrics = lume::FontMetrics::Instance();
  (void)metrics.Load("");

  const lume::TextMetrics one = metrics.Measure("A", 16.0F);
  const lume::TextMetrics two = metrics.Measure("AA", 16.0F);
  if (!Finite(one) || !Finite(two) || one.width <= 0.0F || one.height <= 0.0F ||
      two.width <= one.width) {
    return false;
  }

  // Repeated measurements must come from the same cached value.
  const lume::TextMetrics repeated = metrics.Measure("A", 16.0F);
  if (repeated.width != one.width || repeated.height != one.height ||
      repeated.ascent != one.ascent) {
    return false;
  }

  // Fractional sizes are measured at the requested size: the ascent and line
  // height change at a half pixel instead of snapping to a whole pixel. The
  // fallback metrics path also scales this way. (Widths are compared with the
  // renderer at fractional sizes in test_text_render_parity; hinted monospaced
  // fonts can legitimately keep one advance across a half-pixel step.)
  const lume::TextMetrics whole = metrics.Measure("Hello", 16.0F);
  const lume::TextMetrics fractional = metrics.Measure("Hello", 16.5F);
  return Finite(whole) && Finite(fractional) && fractional.ascent > whole.ascent &&
         fractional.height > whole.height;
}

// One advance per code point, with no kerning or ligature substitution, is the
// model the renderer's TextBlob::MakeFrom actually paints. Layout must not
// apply FreeType kerning that the renderer never draws.
auto TestAdvanceModelMatchesRenderer() -> bool {
  auto& metrics = lume::FontMetrics::Instance();
  if (!metrics.IsLoaded()) {
    return true;
  }

  const lume::TextMetrics a = metrics.Measure("A", 16.0F);
  const lume::TextMetrics v = metrics.Measure("V", 16.0F);
  const lume::TextMetrics av = metrics.Measure("AV", 16.0F);
  if (av.width != a.width + v.width) {
    return false;
  }
  const lume::TextMetrics t = metrics.Measure("T", 16.0F);
  const lume::TextMetrics o = metrics.Measure("o", 16.0F);
  const lume::TextMetrics to = metrics.Measure("To", 16.0F);
  if (to.width != t.width + o.width) {
    return false;
  }

  // "fi" and "ffi" are common ligature candidates, but the renderer maps each
  // code point to its own glyph, so layout must not collapse them either.
  const lume::TextMetrics f = metrics.Measure("f", 16.0F);
  const lume::TextMetrics i = metrics.Measure("i", 16.0F);
  if (metrics.Measure("fi", 16.0F).width != f.width + i.width ||
      metrics.Measure("ffi", 16.0F).width != f.width + f.width + i.width) {
    return false;
  }

  // The same additive model holds at fractional sizes, where the old integer
  // pixel size would also have snapped the advances.
  const lume::TextMetrics fa = metrics.Measure("A", 16.5F);
  const lume::TextMetrics fv = metrics.Measure("V", 16.5F);
  return metrics.Measure("AV", 16.5F).width == fa.width + fv.width;
}

// An unmapped code point reserves half the font size in the renderer's
// advance model, and an invalid UTF-8 tail is consumed as one such code point.
auto TestUnmappedCodePoints() -> bool {
  auto& metrics = lume::FontMetrics::Instance();
  if (!metrics.IsLoaded()) {
    return true;
  }

  for (const float size : {12.0F, 16.0F, 17.25F}) {
    const lume::TextMetrics missing = metrics.Measure(kUnmapped, size);
    const lume::TextMetrics unassigned = metrics.Measure(kAnotherUnmapped, size);
    if (!Finite(missing) || missing.width != size * 0.5F || unassigned.width != size * 0.5F) {
      return false;
    }
  }
  const lume::TextMetrics a = metrics.Measure("A", 16.0F);
  const lume::TextMetrics b = metrics.Measure("B", 16.0F);
  const lume::TextMetrics mixed = metrics.Measure("A\xF4\x8F\xBF\xBF\x42", 16.0F);
  if (mixed.width != a.width + 8.0F + b.width) {
    return false;
  }
  // Two adjacent unmapped code points each reserve half the size.
  const lume::TextMetrics twice = metrics.Measure("A\xF4\x8F\xBF\xBF\xCD\xB8\x42", 16.0F);
  if (twice.width != a.width + 16.0F + b.width) {
    return false;
  }

  const lume::TextMetrics invalid = metrics.Measure("\xFF", 16.0F);
  const lume::TextMetrics invalid_tail = metrics.Measure("A\xFF", 16.0F);
  return invalid.width == 8.0F && invalid_tail.width == a.width + 8.0F;
}

}  // namespace

auto main() -> int {
  if (!TestBasicMetrics() || !TestAdvanceModelMatchesRenderer() || !TestUnmappedCodePoints()) {
    return 1;
  }

  std::println("test_text_metrics: ok");
  return 0;
}
