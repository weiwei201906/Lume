import std;
import lume;

namespace {

constexpr std::string_view kSample = "The quick brown fox jumps over the lazy dog 0123456789";
constexpr std::size_t kMeasures = 200'000;
constexpr float kFontSize = 18.0F;

}  // namespace

auto main() -> int {
  auto& metrics = lume::FontMetrics::Instance();
  (void)metrics.Load("");

  const auto start = std::chrono::steady_clock::now();
  float total_width = 0.0F;
  for (std::size_t i = 0; i < kMeasures; ++i) {
    total_width += metrics.Measure(kSample, kFontSize).width;
  }
  const auto elapsed = std::chrono::steady_clock::now() - start;
  const auto nanoseconds = std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();

  if (total_width <= 0.0F) {
    return 1;
  }
  if (nanoseconds > 10'000'000'000LL) {
    return 1;
  }

  std::println("test_bench_text: {} ns/measure", static_cast<double>(nanoseconds) / kMeasures);
  return 0;
}
