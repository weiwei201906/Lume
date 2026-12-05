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

  std::println("test_text_metrics: ok");
  return 0;
}
