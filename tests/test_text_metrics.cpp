import std;
import lume;

auto main() -> int {
  auto& metrics = lume::FontMetrics::Instance();
  (void)metrics.Load("");

  const lume::TextMetrics one = metrics.Measure("A", 16.0F);
  const lume::TextMetrics two = metrics.Measure("AA", 16.0F);
  if (one.width <= 0.0F || one.height <= 0.0F) {
    return 1;
  }
  if (two.width <= one.width) {
    return 1;
  }

  // Repeated measurements must come from the same cached value.
  const lume::TextMetrics repeated = metrics.Measure("A", 16.0F);
  if (repeated.width != one.width || repeated.height != one.height) {
    return 1;
  }

  // FreeType sizes text in whole pixels, so fractional sizes that round to the
  // same pixel size must measure identically.
  if (metrics.IsLoaded()) {
    const lume::TextMetrics fractional = metrics.Measure("Hello", 16.5F);
    const lume::TextMetrics whole = metrics.Measure("Hello", 16.0F);
    if (fractional.width != whole.width || fractional.height != whole.height) {
      return 1;
    }
  }

  std::println("test_text_metrics: ok");
  return 0;
}
